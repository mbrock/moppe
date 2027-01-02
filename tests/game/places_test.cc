#include <moppe/carpentry/brygga.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/bridge_render.hh>
#include <moppe/game/brygga_render.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/fingerposts.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/market.hh>
#include <moppe/game/parking.hh>
#include <moppe/game/places.hh>
#include <moppe/game/shore_plan.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/weather_roofs.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/character.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/farm_model.hh>
#include <moppe/shared/play_season.hh>
#include <moppe/spatial/geometry.hh>

#include <tests/game/road_fixture.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

using namespace moppe;
using namespace moppe::game;

namespace {
  // A made country: west of x = 2000 a beach falling into a sea at 50 m
  // (its shore at x = 1000); east of it a round hill whose top stands at
  // (3000, 3000), 200 m up; and north of z = 5000 level ground at 81 m
  // holding a lake at 80 m round (1500, 6000), whose outlet runs east
  // down a stream four metres wide along z = 6000.
  constexpr float places_test_sea = 50.0f;

  bool places_test_in_lake (float x, float z) {
    return std::hypot (x - 1500.0f, z - 6000.0f) < 100.0f;
  }

  bool places_test_in_stream (float x, float z) {
    return x >= 1590.0f && std::abs (z - 6000.0f) < 2.0f;
  }

  float places_test_ground (float x, float z) {
    if (z > 5000.0f)
      return places_test_in_lake (x, z)     ? 78.0f
             : places_test_in_stream (x, z) ? 79.5f
                                            : 81.0f;
    if (x < 2000.0f)
      return places_test_sea + (x - 1000.0f) * 0.2f;
    const float r = std::hypot (x - 3000.0f, z - 3000.0f);
    return 200.0f - 0.002f * r * r;
  }

  float places_test_water (float x, float z) {
    if (z > 5000.0f &&
        (places_test_in_lake (x, z) || places_test_in_stream (x, z)))
      return 80.0f;
    return places_test_sea;
  }

  PlaceGround places_test_country () {
    return {
      .ground =
        [] (plan_position_t at) {
          return terrain::surface_elevation_point (
            places_test_ground (plan_value (at).x (), plan_value (at).z ()) *
            u::m);
        },
      .water =
        [] (plan_position_t at) {
          return terrain::surface_elevation_point (
            places_test_water (plan_value (at).x (), plan_value (at).z ()) *
            u::m);
        },
      .sea =
        [] (plan_position_t at) {
          return places_test_water (plan_value (at).x (),
                                    plan_value (at).z ()) <=
                 places_test_sea + 0.05f;
        },
      .current =
        [] (plan_position_t at) {
          return (places_test_in_stream (plan_value (at).x (),
                                         plan_value (at).z ())
                    ? Vec3 (0.8f, 0.0f, 0.0f)
                    : Vec3 (0.0f, 0.0f, 0.0f)) *
                 terrain::water_velocity[u::m / u::s];
        },
      .sea_level = terrain::surface_elevation_point (places_test_sea * u::m),
    };
  }

  // The ground's height under a place, in metres.
  float places_test_ground_under (const PlaceGround& country,
                                  const position_t& at) {
    return terrain::surface_elevation_value (country.ground (plan (at)));
  }

  terrain::RoadNetwork places_test_network (float sanctuary_left) {
    using Kind = terrain::RoadPlace::Kind;
    terrain::RoadNetwork network;
    network.places = {
      { .kind = Kind::Landing, .at = plan_position (1010.0f, 500.0f) },
      { .kind = Kind::Sanctuary,
        .at = plan_position (3000.0f, 3004.0f),
        .abandoned = sanctuary_left * moppe::astronomy::Julian_year },
      { .kind = Kind::LakeOutlet, .at = plan_position (1600.0f, 6000.0f) },
    };
    return network;
  }
}

MOPPE_TEST (shore_plan_uses_the_dry_bank_and_unwraps_the_approach) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  ConvivialPlacesPlan places;
  std::istringstream input (
    "shore-v1 126 4096 10000 10 6100 40 6100 81 2 9990 6100 8 6100");
  const auto visit = read_shore_plan (input, ground, 126, 4096, places);
  const auto& path = visit.trail.points;
  MOPPE_CHECK (places.props.size () == 1);
  const auto& seat = places.props.front ();
  MOPPE_CHECK (seat.kind == ConvivialPropKind::ViewBench);
  MOPPE_CHECK (direction_value (seat.forward)[0] > .99f);
  MOPPE_CHECK (y_of (seat.at) == 81.f * u::m);
  MOPPE_CHECK (length (path.back () - path.front ()) == 18.f * u::m);
  MOPPE_CHECK (places.center_clearings.size () == 9);
  MOPPE_CHECK (!visit.glade);
}

MOPPE_TEST (the_same_tree_yields_to_the_path_and_its_neighbours) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  ConvivialPlacesPlan places;
  std::istringstream input (
    "shore-v1 126 4096 10000 10 6100 40 6100 81 2 9990 6100 8 6100 "
    "glade 60 6100 59 1500 6000");
  const auto visit = read_shore_plan (input, ground, 126, 4096, places);
  MOPPE_CHECK (visit.glade.has_value ());
  const auto& glade = *visit.glade;
  const mov::Trunk tree {
    .root = position (Vec3 (1, 81, 6100)),
    .axis = unit_direction (Vec3 (0, 1, 0)),
    .height = 8.f * u::m,
    .radius = .10f * u::m,
    .clear = 3.f * u::m,
    .tree_index = 7,
  };
  const auto fit = [&] (meters_t x, const auto& stand) {
    const std::array path { plan_position (x, 6040.f * u::m),
                            plan_position (x, 6160.f * u::m) };
    return fit_tree_bench (glade, path, stand, ground);
  };
  const std::array stand { tree };
  const auto far = fit (9998.f * u::m, stand);
  MOPPE_CHECK (far.has_value ());
  MOPPE_CHECK (far->root == tree.root);
  MOPPE_CHECK_NEAR (meters_value (far->inner ()), .4f, .001f);
  MOPPE_CHECK_NEAR (meters_value (far->outer ()), .9f, .001f);
  MOPPE_CHECK (far->last - far->first == 30);
  MOPPE_CHECK (direction_value (far->opening)[0] < -.999f);
  MOPPE_CHECK (direction_value (far->at (far->outlook))[0] > .99f);
  const auto close = fit (9999.f * u::m, stand);
  MOPPE_CHECK (close && close->first > far->first && close->last < far->last);
  MOPPE_CHECK (close->first == TreeBench::turn - close->last);
  const auto opposite = fit (3.f * u::m, stand);
  MOPPE_CHECK (opposite && opposite->first == close->first &&
               opposite->last == close->last &&
               opposite->opening == -close->opening);
  auto other = tree;
  other.root = position (Vec3 (1, 81, 6101.3f));
  other.tree_index = 8;
  other.clear = 1.f * u::m;
  const auto shared = fit (9998.f * u::m, std::array { tree, other });
  MOPPE_CHECK (shared && shared->first > far->first &&
               shared->last == far->last);
  MOPPE_CHECK (!fit (9998.f * u::m, std::array { other }));
  MOPPE_CHECK (!fit (.5f * u::m, stand));
  MOPPE_CHECK (!fit (25.f * u::m, stand));

  test::RecordingRenderer renderer;
  PlacesPlan plan;
  plan.tree_bench = close;
  PlacesLandscape scene;
  scene.rebuild (renderer, plan, ground);
  MOPPE_CHECK (!scene.contacts ().empty ());
  for (const auto& foot : scene.contacts ()) {
    MOPPE_CHECK (foot.kind == render::GroundContact::Kind::timber);
    const auto d = length (moppe::plan (foot.at) - moppe::plan (tree.root));
    MOPPE_CHECK (d - foot.radius >= close->inner ());
    MOPPE_CHECK (d + foot.radius <= close->outer ());
    MOPPE_CHECK (foot.half_length == meters_t {});
  }
  MOPPE_CHECK (!scene.colliders ().empty ());
  for (const auto& post : scene.colliders ()) {
    const auto d = length (moppe::plan (post.root) - moppe::plan (tree.root));
    MOPPE_CHECK (d - post.radius >= close->inner ());
    MOPPE_CHECK (d + post.radius <= close->outer ());
    MOPPE_CHECK (post.height + post.radius == TreeBench::height);
  }
  plan.tree_bench.reset ();
  scene.rebuild (renderer, plan, ground);
  MOPPE_CHECK (scene.contacts ().empty ());
}

MOPPE_TEST (shore_trail_starts_on_a_real_way_across_the_seam) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  terrain::RouteGraph graph;
  auto& way = graph.ways.emplace_back ();
  way.points = { plan_position (9995.f * u::m, 6090.f * u::m),
                 plan_position (9995.f * u::m, 6110.f * u::m) };
  SiteTrail trail;
  trail.points = { plan_position (3.f * u::m, 6100.f * u::m),
                   plan_position (12.f * u::m, 6100.f * u::m) };
  join_shore_trail (trail, graph, ground, 20.f * u::m);
  MOPPE_CHECK (trail.points.size () == 3);
  MOPPE_CHECK (x_of (trail.points.front ()) == -5.f * u::m);
  MOPPE_CHECK (z_of (trail.points.front ()) == 6100.f * u::m);
  MOPPE_CHECK (trail.distance == 17.f * u::m);
  MOPPE_CHECK (length (terrain::torus_offset (trail.post,
                                              trail.points.front (),
                                              ground.period)) > 2.f * u::m);

  // The actual way, too, may have folded to canonical coordinates.
  way.points = { plan_position (9995.f * u::m, 6090.f * u::m),
                 plan_position (5.f * u::m, 6090.f * u::m) };
  trail.points = { plan_position (0.f * u::m, 6094.f * u::m),
                   plan_position (0.f * u::m, 6101.f * u::m) };
  join_shore_trail (trail, graph, ground, 5.f * u::m);
  MOPPE_CHECK (trail.points.size () == 3);
  MOPPE_CHECK (x_of (trail.points.front ()) == 0.f * u::m);
  MOPPE_CHECK (trail.distance == 11.f * u::m);
}

MOPPE_TEST (a_board_reaches_the_pier_by_road_not_as_the_crow_flies) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  const auto point = [] (meters_t x) {
    return plan_position (x, 6100.f * u::m);
  };
  terrain::RouteGraph graph;
  graph.nodes.resize (5);
  using Kind = terrain::PlaceKind;
  using Tier = terrain::WayTier;
  graph.places = {
    { .kind = Kind::Village, .at = point (0.f * u::m), .node = 4 },
    { .kind = Kind::Harbor, .at = point (9860.f * u::m), .node = 2 },
    { .kind = Kind::Village, .at = point (200.f * u::m), .node = 3 },
  };
  // The actual fork is partway along a way that crosses the seam.
  graph.ways = {
    { .from = 0,
      .to = 1,
      .tier = Tier::CountryRoad,
      .length = 100.f * u::m,
      .points = { point (9960.f * u::m),
                  point (9995.f * u::m),
                  point (60.f * u::m) } },
    { .from = 2, .to = 0, .tier = Tier::FaintPath, .length = 100.f * u::m },
    { .from = 1, .to = 3, .tier = Tier::CountryRoad, .length = 140.f * u::m },
  };
  graph.rebuild_incidence ();
  const auto supply = [&] {
    SiteTrail trail;
    trail.points = { point (0.f * u::m),
                     plan_position (0.f * u::m, 6225.f * u::m) };
    return join_shore_trail (trail, graph, ground, 1.f * u::m);
  };
  const auto open = supply ();
  MOPPE_CHECK (open && open->from == graph.places[2].at);
  MOPPE_CHECK (open->distance == 325.f * u::m);
  MOPPE_CHECK_NEAR (seconds_value (open->time), 140.f, .001f);
  graph.ways[2].abandoned = 10.f * age[astronomy::Julian_year];
  const auto detour = supply ();
  MOPPE_CHECK (detour && detour->from == graph.places[1].at);
  MOPPE_CHECK (detour->distance == 265.f * u::m);
  MOPPE_CHECK_NEAR (seconds_value (detour->time), 208.f, .001f);
  MOPPE_CHECK (shore_care (detour) < shore_care (open));
  graph.places[1].abandoned = 25.f * age[astronomy::Julian_year];
  MOPPE_CHECK (!supply ());
  MOPPE_CHECK (shore_care (supply ()) == .1f * proportion[one]);
}

MOPPE_TEST (the_carpenter_keeps_both_grips_on_the_near_edge) {
  Jetty pier;
  pier.root = position (Vec3 (5, 3, 5));
  pier.out = unit_direction (Vec3 (0, 0, 1));
  pier.length = 20.f * u::m;
  auto frame = carpentry::fit_brygga (pier.length,
                                      pier.half_width,
                                      .1f * proportion[one],
                                      [] (meters_t s, meters_t) {
                                        auto h = .32f * u::m - s * .14f;
                                        return carpentry::Sounding { h, h };
                                      });
  MOPPE_CHECK (frame.has_value ());
  pier.fitted = std::make_shared<const carpentry::Brygga> (*frame);
  for (const bool lifting : { true, false }) {
    ShoreRepair board;
    board.place =
      lifting ? ShoreRepair::Place::carried : ShoreRepair::Place::fastened;
    board.station = lifting ? .49f * u::m : frame->length - frame->pitch () / 2;
    WalkerPose walker;
    walker.position =
      spatial::moved (pier.root, pier.out, board.station - .63f * u::m);
    if (lifting)
      walker.position =
        spatial::moved (walker.position, displacement ({}, -.21f * u::m, {}));
    for (int i = 0; i <= 20; ++i) {
      const auto t = i * .05f;
      board.age = lifting ? ShoreRepair::touch +
                              (WalkerPose::pick_time - ShoreRepair::touch) * t
                          : ShoreRepair::touch * t;
      const auto plank = pose_plank (board, pier, &walker, walker.position, {});
      MOPPE_CHECK (plank && walker.lift);
      const auto body = pose_avatar (walker, board.age);
      for (int j : { 0, 1 }) {
        const auto target = spatial::moved (
          walker.position,
          walker.lift->centre +
            along (plank->across (), walker.lift->span * (j ? 1 : -1)));
        const auto gap = (hand_grip (body, j) - target).magnitude ();
        MOPPE_CHECK_NEAR (meters_value (gap), 0.f, .005f);
        const auto local = plank->local (hand_grip (body, j), {});
        MOPPE_CHECK (abs (z_of (local) + frame->pitch () / 2) <= .02f * u::m);
        MOPPE_CHECK (abs (y_of (local)) <= .03f * u::m);
      }
    }
  }
}

MOPPE_TEST (carry_one_board_across_the_world_seam_and_fit_it_by_hand) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                     terrain::surface_elevation_point (10.f * u::m));
  map::rebuild_geometry (surface);
  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 40, 256));
  world.resolution = 129;
  world.water_level = meters_t {};
  GameSession session (world, surface);
  session.start_on_foot ();
  PlacesPlan sites;
  sites.period = plan_extent (256.f * u::m, 256.f * u::m);
  mov::TrunkField field;
  field.set_trunks ({}, sites.period);

  Jetty pier;
  pier.root = position (Vec3 (30, 10.2f, 251.5f));
  pier.out = unit_direction (Vec3 (0, 0, 1));
  pier.length = 12.f * u::m;
  const auto supply = [&] (proportion_t care) {
    auto fit = carpentry::fit_brygga (
      pier.length, pier.half_width, care, [] (meters_t s, meters_t) {
        const auto h = .3f * u::m - s * .14f;
        return carpentry::Sounding { h, h };
      });
    MOPPE_CHECK (fit.has_value ());
    pier.fitted = std::make_shared<const carpentry::Brygga> (*fit);
  };
  auto& state = session.logic ().m_shore_repair;
  using Place = ShoreRepair::Place;
  using Verb = Affordance::Verb;
  std::optional<ShoreRepair::Rest> installed;
  Surroundings around;
  around.world = &world;
  around.surface = &surface;
  around.places = &sites;
  around.pier = &pier;
  const auto stand = [&] (float z) {
    session.walker ().spawn (position (Vec3 (30, 10.2f, z)), pier.out);
  };
  const auto use = [&] (Verb expected) {
    auto a = affordances (session, surface, &around).for_button (Button::use);
    MOPPE_CHECK (a && a->verb == expected);
    InputFrame input;
    input.use = true;
    press_buttons (session, surface, &around, input);
    MOPPE_CHECK (!input.use);
  };
  const auto step = [&] (seconds_t dt) {
    repair::step (session, around, dt);
    repair::sync (field, 7, pier, state, installed);
  };
  supply (.9f * proportion[one]);
  MOPPE_CHECK (!state.deliver (pier));
  supply (.1f * proportion[one]);
  around.trunks = &field;
  auto& avatar = session.logic ().m_customization.avatar;
  for (auto size : { AvatarSize::Tiny, AvatarSize::Giant }) {
    avatar.size = size;
    session.apply_avatar_scale ();
    const auto scale = avatar.scale ().numerical_value_in (one);
    state = {};
    MOPPE_CHECK (state.deliver (pier));
    stand (251.96f);
    step (.1f * u::s);
    use (Verb::lift_plank);
    step (1.f * u::s);
    MOPPE_CHECK (!installed && state.place == Place::carried);
    auto walker = walker_pose (session.walker (), {});
    const auto top =
      pose_plank (state, pier, &walker, walker.position, sites.period);
    MOPPE_CHECK (top && walker.lift);
    const auto height = 1.031f * scale * u::m + carpentry::Brygga::plank / 2;
    MOPPE_CHECK_NEAR (meters_value (y_of (top->at - walker.position)),
                      meters_value (height),
                      .001f);
    MOPPE_CHECK (walker.lift->span * scale < pier.half_width);
    const auto station = state.station;
    // A narrow wall at one end of the board, not in the walker's path.
    const auto wall = top->world (
      displacement (pier.half_width - .05f * u::m, -.025f * u::m, 1.f * u::m));
    field.set_tile_boxes (
      8,
      std::array { mov::SolidBox {
        .center = wall,
        .half_extents = spatial_extent_in_metres (Vec3 (.02f, .04f, .01f)) } });
    field.focus (session.walker ().position ());
    stand (253.96f);
    step (.1f * u::s);
    MOPPE_CHECK (installed && !installed->fastened &&
                 state.place == Place::loose);
    MOPPE_CHECK (installed->station == station);
    // Lift directly into the wall, without a previous pose to sweep from.
    stand (252.96f);
    use (Verb::lift_plank);
    step (1.f * u::s);
    MOPPE_CHECK (installed && installed->station == station);
    field.set_tile_boxes (8, {});
    use (Verb::lift_plank);
    step (1.f * u::s);
    MOPPE_CHECK (!installed && state.place == Place::carried);
  }
  avatar.size = AvatarSize::Normal;
  session.apply_avatar_scale ();
  state = {};
  MOPPE_CHECK (state.deliver (pier));
  MOPPE_CHECK (!state.deliver (pier));
  stand (251.4f);
  step (.1f * u::s);
  MOPPE_CHECK (installed && !installed->fastened);
  const auto first = field.box_revision ();
  use (Verb::lift_plank);
  step (.1f * u::s);
  MOPPE_CHECK (first == field.box_revision ());
  step (.8f * u::s);
  MOPPE_CHECK (!installed && state.place == Place::carried);

  stand (1.f);
  step (.1f * u::s);
  use (Verb::lower_plank);
  step (1.f * u::s);
  MOPPE_CHECK (installed && !installed->fastened);
  MOPPE_CHECK_NEAR (meters_value (installed->station), 5.97f, .001f);
  use (Verb::lift_plank);
  step (1.f * u::s);
  stand (3.f);
  step (.1f * u::s);
  stand (48.f);
  step (.1f * u::s);
  MOPPE_CHECK (state.place == Place::loose && installed);
  MOPPE_CHECK_NEAR (meters_value (installed->station), 7.97f, .001f);
  // A stale pickup from the other end cannot reach across the world.
  perform (session, surface, &around, { .verb = Verb::lift_plank });
  MOPPE_CHECK (state.place == Place::loose);
  stand (3.f);
  use (Verb::lift_plank);
  step (1.f * u::s);
  perform (session, surface, &around, { .verb = Verb::mend_pier });
  MOPPE_CHECK (state.place == Place::carried && !installed);
  stand (6.9f);
  use (Verb::mend_pier);
  step (.25f * u::s);
  MOPPE_CHECK (!installed);
  const auto heel = position (Vec3 (30, 10.2f, 7.41f));
  field.focus (heel);
  const auto support = [&] {
    return mov::Character::probe_objects (
      heel, .25f * u::m, &field, .06f * u::m, {});
  };
  MOPPE_CHECK (!support ().found);
  step (.25f * u::s);
  MOPPE_CHECK (installed && installed->fastened);
  field.focus (heel);
  MOPPE_CHECK (support ().found);
  MOPPE_CHECK_NEAR (meters_value (support ().height), 10.2f, .003f);
  auto boxes = field.gather_boxes (session.walker ().position (), 2.f * u::m);
  MOPPE_CHECK (boxes.size () == 1 && boxes[0].walkable_floor);
  const auto& box = boxes[0];
  MOPPE_CHECK_NEAR (
    meters_value (y_of (box.center) + pier.fitted->plank / 2), 10.2f, .001f);
  MOPPE_CHECK_NEAR (
    meters_value (z_of (box.center) + pier.fitted->pitch () / 2), 7.5f, .001f);
  const auto final = field.box_revision ();
  step (1.f * u::s);
  MOPPE_CHECK (field.box_revision () == final && !state.deliver (pier));
  MOPPE_CHECK (pier.fitted->missing_end () && !pier.fitted->tended ());
  state = {};
  step (.1f * u::s);
  MOPPE_CHECK (!support ().found);
  MOPPE_CHECK (
    field.gather_boxes (session.walker ().position (), 2.f * u::m).empty ());
}

MOPPE_TEST (the_fitted_floor_ends_at_the_last_sound_tread) {
  auto ground = places_test_country ();
  test::RecordingRenderer renderer;
  PlacesPlan plan;
  auto& pier = plan.stages.emplace_back ();
  pier.root = position (Vec3 (1500, 80.5f, 6000));
  pier.out = unit_direction (Vec3 (.6f, 0, .8f));
  pier.length = 12.f * u::m;
  pier.deck = terrain::surface_elevation_point (80.5f * u::m);
  PlacesLandscape scene;
  for (const auto care : { .9f, .1f }) {
    const auto frame =
      carpentry::fit_brygga (pier.length,
                             pier.half_width,
                             care * proportion[one],
                             [] (meters_t s, meters_t x) {
                               const auto h = .3f * u::m - s * .14f + x * .008f;
                               return carpentry::Sounding { h, h };
                             });
    MOPPE_CHECK (frame.has_value ());
    pier.fitted = std::make_shared<const carpentry::Brygga> (*frame);
    scene.rebuild (renderer, plan, ground);
    MOPPE_CHECK (std::ranges::count (
                   scene.floors (), true, &mov::SolidBox::walkable_floor) == 1);
    const auto& slab = scene.floors ().front ();
    MOPPE_CHECK (slab.walkable_floor && slab.z_axis == pier.out);
    const auto top =
      y_of (slab.center) + extent_value (slab.half_extents)[1] * u::m;
    MOPPE_CHECK (top == y_of (pier.root));
    const auto tip = spatial::moved (
      slab.center, pier.out, extent_value (slab.half_extents)[2] * u::m);
    MOPPE_CHECK_NEAR (
      meters_value (length (moppe::plan (tip) - moppe::plan (pier.root))),
      meters_value (frame->floor_length ()),
      .001f);
    MOPPE_CHECK (scene.contacts ().size () == frame->feet.size ());
    MOPPE_CHECK (scene.contacts ().front ().kind ==
                 render::GroundContact::Kind::stone);
    MOPPE_CHECK (scene.contacts ().back ().kind ==
                 render::GroundContact::Kind::timber);
    MOPPE_CHECK (!scene.moored_boats ().empty () == frame->tended ());
    mov::TrunkField field;
    field.set_trunks (scene.colliders (), plan.period);
    field.append_boxes (scene.floors ());
    const auto boat = terrain::at_elevation (
      pier.rowboat_position (), ground.water (pier.rowboat_position ()));
    field.focus (boat);
    const auto hull = [&] (meters_t across) {
      const auto p =
        spatial::moved (boat, -spatial::left_of (pier.out), across);
      return field
        .cast_down (spatial::moved (p, displacement ({}, 1.f * u::m, {})),
                    .04f * u::m,
                    1.3f * u::m)
        .hit;
    };
    MOPPE_CHECK (hull (.5f * u::m) == frame->tended ());
    MOPPE_CHECK (!hull (1.f * u::m));
    MOPPE_CHECK (scene.harbor_lanterns ().size () ==
                 unsigned (frame->tended ()));
  }
  plan.stages.clear ();
  scene.rebuild (renderer, plan, ground);
  MOPPE_CHECK (scene.contacts ().empty () && scene.floors ().empty ());
  MOPPE_CHECK (scene.moored_boats ().empty ());
}

MOPPE_TEST (shore_plan_cannot_cut_across_a_new_channel_or_lose_the_fork) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  terrain::RouteGraph graph;
  const char* text =
    "shore-v1 126 4096 10000 1640 6012 1620 6012 81 2 1640 5980 1640 6010";
  ConvivialPlacesPlan places;
  places.props.emplace_back ();
  places.center_jetties.emplace_back ();
  for (bool missing : { true, false }) {
    std::istringstream input (text);
    bool rejected = false;
    try {
      read_shore_plan (
        input, ground, 126, 4096, places, missing ? &graph : nullptr);
    } catch (const std::runtime_error&) {
      rejected = true;
    }
    MOPPE_CHECK (rejected);
    MOPPE_CHECK (places.props.size () == 1);
    MOPPE_CHECK (places.center_jetties.size () == 1);
    MOPPE_CHECK (places.center_clearings.empty ());
  }
}

MOPPE_TEST (shore_plan_fits_the_deck_to_the_lake_beyond_dry_ground) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  ground.ground = [] (plan_position_t p) {
    return terrain::surface_elevation_point (80.f * u::m +
                                             (1400.f * u::m - x_of (p)) * .05f);
  };
  ground.water = [] (plan_position_t p) {
    return terrain::surface_elevation_point (
      x_of (p) > 1400.f * u::m ? 80.f * u::m : 50.f * u::m);
  };
  ConvivialPlacesPlan places;
  std::istringstream input (
    "shore-v1 126 4096 10000 1380 6100 1400 6090 81 2 1380 6098 1396 6098");
  const auto visit = read_shore_plan (input, ground, 126, 4096, places);
  MOPPE_CHECK (visit.jetty.has_value ());
  const auto& pier = *visit.jetty;
  MOPPE_CHECK (pier.length == 12.f * u::m);
  MOPPE_CHECK (direction_value (places.props.front ().forward)[2] < -.4f);
  MOPPE_CHECK (direction_value (pier.out)[2] == 0.f);
  const auto boat = pier.rowboat_position ();
  MOPPE_CHECK (ground.water (boat) - ground.ground (boat) >= .25f * u::m);
  MOPPE_CHECK_NEAR (
    terrain::surface_elevation_value (pier.deck), 80.32f, .001f);

  // The actual stand on the original bank has a pine just over a
  // metre along the proposed centreline. Turn aside but keep the tree,
  // the end of the tread and the same lake.
  const mov::Trunk pine {
    .root = position (Vec3 (1397.11f, 80.12f, 6098.125f)),
    .height = 3.4f * u::m,
    .radius = .046f * u::m,
  };
  const auto quiet = fit_shore_trees (pier, ground, {}, 5.f * u::m);
  MOPPE_CHECK (quiet && quiet->root == pier.root && quiet->out == pier.out);
  const auto tangent =
    fit_shore_trees (pier, ground, std::array { pine }, 5.f * u::m);
  MOPPE_CHECK (tangent.has_value ());
  MOPPE_CHECK (tangent->deck == pier.deck);
  MOPPE_CHECK (x_of (tangent->root) < x_of (pier.root));
  MOPPE_CHECK (z_of (tangent->root) == z_of (pier.root));
  const auto side = spatial::left_of (tangent->out);
  {
    test::RecordingRenderer renderer;
    PlacesPlan plan;
    plan.stages.push_back (*tangent);
    PlacesLandscape scene;
    scene.rebuild (renderer, plan, ground);
    MOPPE_CHECK (!scene.contacts ().empty ());
    for (const auto& foot : scene.contacts ()) {
      MOPPE_CHECK (foot.kind == render::GroundContact::Kind::timber);
      MOPPE_CHECK (foot.half_length == .08f * u::m);
      MOPPE_CHECK (foot.radius == foot.half_length);
      MOPPE_CHECK (foot.along == tangent->out);
      const auto dist = abs (dot (foot.at - tangent->root, side));
      MOPPE_CHECK_NEAR (meters_value (meters_t (dist)),
                        meters_value (pier.half_width) - .06f,
                        .002f);
    }
  }
  const auto across = abs (dot (pine.root - tangent->root, side));
  MOPPE_CHECK_NEAR (
    meters_value (meters_t (across) - pine.radius - pier.half_width),
    .31f,
    .01f);
  MOPPE_CHECK (ground.water (tangent->rowboat_position ()) -
                 ground.ground (tangent->rowboat_position ()) >=
               .25f * u::m);
  MOPPE_CHECK (
    !fit_shore_trees (pier, ground, std::array { pine }, meters_t {}));

  // The aft end of the long-tail still lies over the shallow shelf.
  MOPPE_CHECK (!shore_skiff_berth (pier, ground));
  auto deeper = pier;
  deeper.length += 1.f * u::m;
  const auto launch = shore_skiff_berth (deeper, ground);
  MOPPE_CHECK (launch.has_value ());
  MOPPE_CHECK (y_of (*launch) == 80.f * u::m);
  MOPPE_CHECK ((z_of (*launch) - z_of (pier.root)) *
                 (z_of (boat) - z_of (pier.root)) <
               square_meters_t {});
  const auto original = ground.ground;
  ground.ground = [original] (plan_position_t p) {
    if (abs (x_of (p) - 1421.f * u::m) < .7f * u::m)
      return terrain::surface_elevation_point (79.9f * u::m);
    return original (p);
  };
  MOPPE_CHECK (!shore_skiff_berth (deeper, ground));
}

MOPPE_TEST (shore_plan_can_raise_a_shelf_under_its_own_seat) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  ConvivialPlacesPlan places;
  std::istringstream input (
    "shore-v2 126 4096 10000 1500 6000 80 1 1402 6000 10 "
    "1403 6002 1430 6002 80.36 2 1380 6000 1412 6000");
  const auto visit = read_shore_plan (input, ground, 126, 4096, places);
  MOPPE_CHECK (places.earthworks.size () == 1);
  const auto& pad = places.earthworks.pads ().front ();
  MOPPE_CHECK (pad.raise_bank);
  MOPPE_CHECK_NEAR (
    meters_value (y_of (places.props.front ().at)), 80.36f, .001f);
  MOPPE_CHECK (!visit.jetty);
  MOPPE_CHECK (ground.ground (pad.center) < ground.water (pad.center));
}

MOPPE_TEST (shore_plan_rejects_mismatches_before_placing_anything) {
  auto ground = places_test_country ();
  ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
  for (const char* record :
       { "shore-v1 123 4096 10000 10 6100 40 6100 81 2 1 6100 8 6100",
         "shore-v1 126 4096 10000 1500 6000 1600 6000 78 2 1490 6000 1500 6000",
         "shore-v1 126 4096 10000 10 6100 40 6100 81 2 190 6100 8 6100",
         "shore-v1 126 4096 10000 10 6100 40 6100 81 2 8 6100",
         "shore-v1 126 4096 10000 10 6100 40 6100 81 2 1 6100 8 6100 "
         "glade 80 6100 -5 1500 6000",
         "shore-v1 126 4096 10000 10 6100 40 6100 81 2 1 6100 8 6100 "
         "glade 80 6100 20 1540 6500",
         "shore-v2 126 4096 10000 1500 6000 81 1 1400 6000 10 "
         "1380 6000 1400 6000 81 2 1379 6000 1390 6000",
         "shore-v2 126 4096 10000 1500 6000 80 1 1400 6000 1100 "
         "1380 6000 1400 6000 81 2 1379 6000 1390 6000",
         "shore-v2 126 4096 10000 1500 6000 80 1 990 2000 10 "
         "1380 6000 1400 6000 81 2 1379 6000 1390 6000" }) {
    ConvivialPlacesPlan places;
    std::istringstream input (record);
    bool rejected = false;
    try {
      read_shore_plan (input, ground, 126, 4096, places);
    } catch (const std::runtime_error&) {
      rejected = true;
    }
    MOPPE_CHECK (rejected && places.props.empty ());
    MOPPE_CHECK (places.center_clearings.empty ());
    MOPPE_CHECK (places.earthworks.empty ());
  }
}

MOPPE_TEST (the_landing_jetty_runs_out_to_water_deep_enough_to_moor) {
  const PlaceGround country = places_test_country ();
  const PlacesPlan plan = plan_places (places_test_network (0.0f), country, 1);
  MOPPE_CHECK (plan.landing.has_value ());
  if (!plan.landing)
    return;
  const Landing& landing = *plan.landing;
  // Out to sea, which lies west, from where the beach comes up to the
  // deck.
  MOPPE_CHECK (direction_value (landing.jetty.out)[0] < -0.9f);
  MOPPE_CHECK_NEAR (places_test_ground_under (country, landing.jetty.root),
                    terrain::surface_elevation_value (landing.jetty.deck),
                    0.3f);
  // The skiff lies afloat beside its head, bow to the land.
  const float depth =
    places_test_sea -
    places_test_ground_under (country,
                              landing.berth.point_for (terrain::world_origin,
                                                       landing.jetty.root,
                                                       plan.period));
  MOPPE_CHECK (depth > 1.5f);
  MOPPE_CHECK (direction_value (landing.berth_forward)[0] > 0.9f);
  MOPPE_CHECK (cleared (plan, landing.jetty.root));
  test::RecordingRenderer renderer;
  PlacesLandscape scene;
  scene.rebuild (renderer, plan, country);
  mov::TrunkField field;
  field.set_trunks (scene.colliders (), plan.period);
  field.append_boxes (scene.floors ());
  const auto foot = landing.bollard.point_for (
    terrain::world_origin, landing.jetty.root, plan.period);
  field.focus (foot);
  const auto post =
    field.cast_down (spatial::moved (foot, displacement ({}, 1.f * u::m, {})),
                     .03f * u::m,
                     .6f * u::m);
  MOPPE_CHECK (post.hit);
  MOPPE_CHECK_NEAR (meters_value (y_of (post.point) - y_of (foot)), .55f, .01f);
}

MOPPE_TEST (a_sanctuary_stands_on_its_summit_and_falls_once_left) {
  const PlaceGround country = places_test_country ();
  const PlacesPlan kept = plan_places (places_test_network (0.0f), country, 1);
  const PlacesPlan left =
    plan_places (places_test_network (900.0f), country, 1);
  MOPPE_CHECK (kept.sanctuaries.size () == 1 && left.sanctuaries.size () == 1);
  if (kept.sanctuaries.empty () || left.sanctuaries.empty ())
    return;
  const game::Sanctuary& s = kept.sanctuaries[0];
  // On the top, not where the planner's coarse node put it.
  const Vec3& centre = position_value (s.centre);
  MOPPE_CHECK (std::hypot (centre[0] - 3000.0f, centre[2] - 3000.0f) < 1.5f);
  MOPPE_CHECK (s.kept && s.ruin == 0.0f * proportion[one]);
  MOPPE_CHECK (position_value (s.hearth)[1] > 200.3f);
  // A walker at the platform's edge can light it; one at the wall
  // cannot.
  MOPPE_CHECK (
    sanctuary_at_hand (
      kept, position (position_value (s.hearth) + Vec3 (2.0f, 0, 0))) == 0u);
  MOPPE_CHECK (!sanctuary_at_hand (
    kept,
    s.centre +
      quantity_cast<isq::position_vector> (along (s.gate, s.wall_radius))));
  // Long left, the stones have tumbled and the platform stands lower.
  const game::Sanctuary& ruin = left.sanctuaries[0];
  MOPPE_CHECK (!ruin.kept && ruin.ruin > 0.5f * proportion[one]);
  MOPPE_CHECK (position_value (ruin.hearth)[1] <
               position_value (s.hearth)[1] - 0.1f);
}

MOPPE_TEST (streamed_summit_moves_its_hearth_and_walls_together) {
  auto ground = places_test_country ();
  auto network = places_test_network (0.0f);
  network.places = { network.places[1] };
  auto places = plan_places (network, ground, 14);
  test::RecordingRenderer renderer;
  PlacesLandscape landscape;
  landscape.rebuild (renderer, places, ground);
  MOPPE_CHECK (!landscape.colliders ().empty ());
  if (landscape.colliders ().empty ())
    return;
  const auto hearth = places.sanctuaries.front ().hearth;
  const auto wall = landscape.colliders ().front ().root;
  const auto original = ground.ground;
  constexpr meters_t fall = 1.25f * u::m;
  ground.ground = [original, fall] (plan_position_t p) {
    return original (p) - fall;
  };
  MOPPE_CHECK (landscape.settle_summits (renderer, places, ground));
  MOPPE_CHECK (abs (y_of (places.sanctuaries.front ().hearth) - y_of (hearth) +
                    fall) < 0.001f * u::m);
  MOPPE_CHECK (abs (y_of (landscape.colliders ().front ().root) - y_of (wall) +
                    fall) < 0.001f * u::m);
  MOPPE_CHECK (!landscape.settle_summits (renderer, places, ground));

  // Start the stonework's shading. Queue a newer fit before the
  // result can be collected. The worker must leave the renderer alone.
  landscape.poll_shading (renderer);

  // Refit from a distant aircraft. No worker may mutate the published
  // hearth, colliders or renderer, even after it has finished its job.
  FrameWorkers workers;
  ground.ground = original;
  FrameWorkers::Batch batch (workers);
  const position_t distant = position (Vec3 (0, 1000, 0));
  const auto before = renderer.baked_vertex_counts.size ();
  const bool immediate = landscape.settle_summits (
    renderer,
    places,
    ground,
    PlacesLandscape::Stream { batch, distant, distant });
  batch.finish ();
  MOPPE_CHECK (immediate != batch.parallel ());
  if (batch.parallel ()) {
    MOPPE_CHECK (renderer.baked_vertex_counts.size () == before);
    MOPPE_CHECK (places.sanctuaries.front ().hearth != hearth);
    MOPPE_CHECK (landscape.colliders ().front ().root != wall);
  }
  MOPPE_CHECK (landscape.finish_summits (renderer, places) ==
               batch.parallel ());
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == before + 1);
  MOPPE_CHECK (places.sanctuaries.front ().hearth == hearth);
  MOPPE_CHECK (landscape.colliders ().front ().root == wall);
  MOPPE_CHECK (!landscape.finish_summits (renderer, places));
  MOPPE_CHECK (!landscape.settle_summits (renderer, places, ground));

  // A remote camera must not defer an update around the player.
  ground.ground = [original, fall] (plan_position_t p) {
    return original (p) - fall;
  };
  FrameWorkers::Batch close (workers);
  MOPPE_CHECK (landscape.settle_summits (
    renderer,
    places,
    ground,
    PlacesLandscape::Stream { close, distant, wall }));
  close.finish ();
  MOPPE_CHECK (!landscape.finish_summits (renderer, places));
  // A new world may replace the pieces while the earlier query is out.
  // Its first frame must never inherit an old answer.
  landscape.rebuild (renderer, places, ground);
  const auto installed = renderer.baked_vertex_counts.size ();
  landscape.poll_shading (renderer);
  MOPPE_CHECK (renderer.baked_vertex_counts.size () == installed);
}

MOPPE_TEST (the_mill_turns_its_wheel_in_the_outlet_stream) {
  const PlaceGround country = places_test_country ();
  const PlacesPlan plan = plan_places (places_test_network (0.0f), country, 1);
  MOPPE_CHECK (plan.farms.size () == 1);
  if (plan.farms.empty ())
    return;
  const Farm& farm = plan.farms[0];
  const Building* mill = nullptr;
  for (const Building& b : farm.buildings)
    if (b.kind == Building::Kind::mill)
      mill = &b;
  MOPPE_CHECK (mill != nullptr);
  MOPPE_CHECK (farm.buildings.size () >= 2);
  if (!mill)
    return;
  // Downstream of the outlet, on dry ground beside the stream...
  const Vec3& mill_at = position_value (mill->at);
  MOPPE_CHECK (mill_at[0] > 1605.0f && mill_at[0] < 1645.0f);
  MOPPE_CHECK (!places_test_in_stream (mill_at[0], mill_at[2]));
  // ...with the wheel's axle over the water.
  const Vec3 forward = direction_value (mill->forward);
  const Vec3 left (forward[2], 0.0f, -forward[0]);
  const Vec3 axle = mill_at + left * farm_model::mill_axle[0] +
                    forward * farm_model::mill_axle[2];
  MOPPE_CHECK (std::abs (axle[2] - 6000.0f) < 2.2f);
  test::RecordingRenderer renderer;
  PlacesLandscape scene;
  PlacesPlan site;
  site.farms.push_back ({ .buildings = { *mill } });
  for (bool ruined : { false, true }) {
    site.farms.front ().ruined = ruined;
    scene.rebuild (renderer, site, country);
    mov::TrunkField field;
    field.set_trunks (scene.colliders (), site.period);
    field.append_boxes (scene.floors ());
    field.focus (mill->at);
    const auto hit = [&] (meters_t z) {
      const position_t start = spatial::moved (
        position (axle),
        along (mill->forward, z) + displacement ({}, 4.f * u::m, {}));
      return field.cast_down (start, .04f * u::m, 3.f * u::m).hit;
    };
    MOPPE_CHECK (hit (1.4f * u::m) == !ruined);
    MOPPE_CHECK (!hit (2.3f * u::m));
  }
  // The house and barn keep off the water.
  for (const Building& b : farm.buildings)
    if (b.kind != Building::Kind::mill)
      MOPPE_CHECK (!places_test_in_lake (position_value (b.at)[0],
                                         position_value (b.at)[2]) &&
                   std::abs (position_value (b.at)[2] - 6000.0f) > 8.0f);
}

MOPPE_TEST (a_beacon_catches_burns_and_dies_down) {
  const auto burn = [] (double lit, double out, double now) {
    return beacon_burn (play_time (lit), play_time (out), play_time (now))
      .numerical_value_in (one);
  };
  MOPPE_CHECK (burn (-100.0, -100.0, 10.0) == 0.0f);
  MOPPE_CHECK (burn (0.0, -100.0, 1.0) < 0.2f);
  MOPPE_CHECK_NEAR (burn (0.0, -100.0, 20.0), 1.0f, 1e-5f);
  MOPPE_CHECK (burn (0.0, 20.0, 20.5) > 0.5f);
  MOPPE_CHECK (burn (0.0, 20.0, 30.0) == 0.0f);
}

MOPPE_TEST (fine_relief_stays_out_of_lived_in_farm_buildings) {
  PlacesPlan sites;
  sites.period = plan_extent (160.f * u::m, 160.f * u::m);
  const auto building = [] (Building::Kind kind, float z) {
    return Building { .kind = kind,
                      .at = position (Vec3 (2.f, 10.f, z)),
                      .forward = unit_direction (Vec3 (1, 0, 0)) };
  };
  sites.farms.push_back (
    { .buildings = { building (Building::Kind::house, 20),
                     building (Building::Kind::barn, 60),
                     building (Building::Kind::mill, 100) } });
  sites.farms.push_back (
    { .buildings = { building (Building::Kind::house, 140) }, .ruined = true });
  terrain::SiteEarthworks works (sites.period);
  add_farm_pads (works, sites.farms);
  MOPPE_CHECK (works.size () == 2);
  const auto low = terrain::surface_elevation_point (8.f * u::m);
  const auto high = terrain::surface_elevation_point (12.f * u::m);
  const auto sill = terrain::surface_elevation_point (10.f * u::m);
  // Uphill at the back, across the world seam. Downhill at the ramp.
  for (const auto p : { plan_position (159.9f, 23.f),
                        plan_position (158.2f, 54.6f),
                        plan_position (6.9f, 59.5f) }) {
    const auto floor = floor_at (sites, p);
    MOPPE_CHECK (floor && *floor > sill);
    MOPPE_CHECK (works.ground (p, high) == sill);
    MOPPE_CHECK (works.ground (p, low) == sill);
  }
  for (const auto z : { 40.f, 100.f, 140.f })
    MOPPE_CHECK (works.ground (plan_position (2.f, z), high) == high);
}

// A farmhouse can be walked into: straight at its open door the hiker
// climbs the step onto the floor and into the room, while straight at
// the wall beside it they stay outside.
MOPPE_TEST (the_farmhouse_is_walked_into_through_its_door) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (128, 0, 128))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (128, 20, 128));
  world.resolution = 129;
  world.water_level = 0 * u::m;
  // Its front faces +x, so the model's x (its left) runs along -z.
  const Vec3 at (64, 10, 64), forward (1, 0, 0), left (0, 0, -1);
  PlacesPlan plan;
  plan.farms.push_back (
    { .buildings = { { .kind = Building::Kind::house,
                       .at = position (at),
                       .forward = unit_direction (forward) } } });
  const PlaceGround ground {
    .ground =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (10.0f * u::m);
      },
    .water =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (0.0f * u::m);
      },
    .sea = [] (plan_position_t) { return false; },
    .current =
      [] (plan_position_t) {
        return Vec3 () * terrain::water_velocity[u::m / u::s];
      },
  };
  test::RecordingRenderer renderer;
  PlacesLandscape landscape;
  landscape.rebuild (renderer, plan, ground);
  mov::TrunkField trunks;
  trunks.set_trunks (landscape.colliders (),
                     plan_extent (0.0f * u::m, 0.0f * u::m));
  trunks.append_boxes (landscape.floors ());
  trunks.focus (position (at));
  // Probe between the old support rails, far from any furniture.
  for (meters_t z : { .5f * u::m, .7f * u::m, .9f * u::m }) {
    const auto hit = trunks.cast_down (
      spatial::moved (position (at),
                      along (unit_direction (forward), z) +
                        displacement ({}, 1.f * u::m, {}) -
                        along (unit_direction (left), 2.f * u::m)),
      .04f * u::m,
      1.f * u::m);
    MOPPE_CHECK (hit.hit);
    MOPPE_CHECK_NEAR (meters_value (y_of (hit.point)), at[1] + .64f, .01f);
  }
  const auto walk_at = [&] (float aside) {
    GameSession session (world, surface);
    session.start_on_foot ();
    // The bare session parks the police car at (66, 66), in the doorway.
    session.fleet ().police_car.place (position (Vec3 (88, 10, 66)),
                                       unit_direction (forward));
    const Vec3 from = at + forward * 9.0f + left * aside;
    session.walker ().spawn (position (from), unit_direction (-forward));
    for (int i = 0; i < 60 * 9; ++i)
      advance_game_session (world,
                            surface,
                            session,
                            InputFrame { .drive = 0.5f * control_signal[one] },
                            seconds (1.0f / 60.0f),
                            &trunks);
    return position_value (session.walker ().position ());
  };
  // The doorway is at x -0.9 of the model, its left.
  const Vec3 in = walk_at (-0.9f);
  MOPPE_CHECK (dot (in - at, forward) < 1.0f);
  MOPPE_CHECK_NEAR (in[1], at[1] + 0.64f, 0.1f);
  const Vec3 out = walk_at (1.6f);
  MOPPE_CHECK (dot (out - at, forward) > 2.5f);
  // In play the feet see both the scene colliders and the heightfield
  // with the dry boards and threshold folded into it.
  mov::attach_floors (surface,
                      [&] (plan_position_t p) { return floor_at (plan, p); });
  const Vec3 entered = walk_at (-.9f);
  mov::attach_floors (surface, {});
  MOPPE_CHECK (dot (entered - at, forward) < 1.f);
  MOPPE_CHECK_NEAR (entered[1], at[1] + .64f, .1f);
}

MOPPE_TEST (floor_index_preserves_ramps_and_plan_order_across_seams) {
  PlacesPlan plan;
  plan.period = plan_extent (1024.0f * u::m, 512.0f * u::m);
  const auto barn = [] (meters_t y, meters_t z) {
    return Building { .kind = Building::Kind::barn,
                      .at = at_height (plan_position (0.f * u::m, z), y),
                      .forward = unit_direction (Vec3 (0, 0, 1)) };
  };
  plan.farms.push_back (
    { .buildings = { barn (3.f * u::m, 0.f * u::m) }, .ruined = true });
  plan.farms.push_back ({ .buildings = { barn (7.f * u::m, 240.f * u::m),
                                         barn (8.f * u::m, 511.f * u::m) } });
  plan.farms.push_back ({ .buildings = { barn (9.f * u::m, 0.f * u::m) } });
  auto indexed = plan;
  indexed.index_footprints ();
  for (int iz = -64; iz <= 64; ++iz)
    for (int z : { -513, 0, 240, 1024 })
      for (meters_t x :
           { -1024.f * u::m, 1.5f * u::m, 4.f * u::m, 1029.f * u::m }) {
        const auto p = plan_position (x, (z + iz * 0.125f) * u::m);
        MOPPE_CHECK (floor_at (plan, p) == floor_at (indexed, p));
      }
}

// The barn is walked into up the ramp to its open doors and onto its
// floor, where the animals stand too (floor_at); its walls keep the
// hiker out beside the doors.
MOPPE_TEST (the_barn_is_walked_into_up_its_ramp) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (128, 0, 128))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  game::WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (128, 20, 128));
  world.resolution = 129;
  world.water_level = 0 * u::m;
  const Vec3 at (64, 10, 64), forward (1, 0, 0), left (0, 0, -1);
  PlacesPlan plan;
  plan.farms.push_back (
    { .buildings = { { .kind = Building::Kind::barn,
                       .at = position (at),
                       .forward = unit_direction (forward) } } });
  const PlaceGround ground {
    .ground =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (10.0f * u::m);
      },
    .water =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (0.0f * u::m);
      },
    .sea = [] (plan_position_t) { return false; },
    .current =
      [] (plan_position_t) {
        return Vec3 () * terrain::water_velocity[u::m / u::s];
      },
  };
  // The floor inside, and the ramp falling from the sill to the ground.
  const float floor = at[1] + farm_model::barn_floor[1];
  const Vec3 middle = at + forward * -1.0f;
  MOPPE_CHECK_NEAR (terrain::surface_elevation_value (*floor_at (
                      plan, moppe::plan_position (moppe::plan (middle)))),
                    floor,
                    1e-4f);
  float last = floor + 0.01f;
  for (meters_t d = barn_front + 0.05f * u::m;
       d < barn_front + barn_ramp_length;
       d += 0.3f * u::m) {
    const Vec3 p = at + forward * meters_value (d);
    const std::optional<terrain::SurfaceElevation> h =
      floor_at (plan, moppe::plan_position (moppe::plan (p)));
    MOPPE_CHECK (h && terrain::surface_elevation_value (*h) < last);
    last = h ? terrain::surface_elevation_value (*h) : last;
  }
  // Its foot is set into the ground.
  MOPPE_CHECK (last < at[1] + 0.05f);
  const Vec3 yard =
    at + forward * meters_value (barn_front + barn_ramp_length + 1.0f * u::m);
  MOPPE_CHECK (!floor_at (plan, moppe::plan_position (moppe::plan (yard))));

  test::RecordingRenderer renderer;
  PlacesLandscape landscape;
  landscape.rebuild (renderer, plan, ground);
  mov::TrunkField trunks;
  trunks.set_trunks (landscape.colliders (),
                     plan_extent (0.0f * u::m, 0.0f * u::m));
  trunks.append_boxes (landscape.floors ());
  trunks.focus (position (at));
  const auto above_barn = [&] (meters_t z, meters_t height) {
    return spatial::moved (position (at),
                           along (unit_direction (forward), z) +
                             displacement ({}, height, {}));
  };
  for (meters_t z : { 4.2f * u::m, 4.65f * u::m, 5.1f * u::m }) {
    const position_t p = above_barn (z, 1.f * u::m);
    const auto hit = trunks.cast_down (p, .04f * u::m, 1.f * u::m);
    const auto expected = floor_at (plan, moppe::plan (p));
    MOPPE_CHECK (hit.hit && expected);
    if (expected)
      MOPPE_CHECK_NEAR (meters_value (y_of (hit.point)),
                        terrain::surface_elevation_value (*expected),
                        .01f);
  }
  for (meters_t z : { -2.f * u::m, 2.f * u::m }) {
    const auto roof =
      trunks.cast_down (above_barn (z, 8.f * u::m), .05f * u::m, 3.f * u::m);
    MOPPE_CHECK (roof.hit);
  }
  const auto walk_at = [&] (float aside) {
    GameSession session (world, surface);
    session.start_on_foot ();
    const Vec3 from = at + forward * 12.0f + left * aside;
    session.walker ().spawn (position (from), unit_direction (-forward));
    for (int i = 0; i < 60 * 11; ++i)
      advance_game_session (world,
                            surface,
                            session,
                            InputFrame { .drive = 0.5f * control_signal[one] },
                            seconds (1.0f / 60.0f),
                            &trunks);
    return position_value (session.walker ().position ());
  };
  const Vec3 in = walk_at (0.3f);
  MOPPE_CHECK (dot (in - at, forward) < meters_value (barn_front) - 0.5f);
  MOPPE_CHECK_NEAR (in[1], floor, 0.1f);
  const Vec3 out = walk_at (meters_value (barn_door_half) + 2.0f);
  MOPPE_CHECK (dot (out - at, forward) > meters_value (barn_front));
}

MOPPE_TEST (tiered_bridges_bog_boardwalks_and_roadside_craft_build_meshes) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (2560, 0, 2560))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (40.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  terrain::RoadNetwork network;
  const auto make_way =
    [] (terrain::Road::Kind kind, terrain::WayTier tier, meters_t z) {
      terrain::Road r { .kind = kind, .tier = tier };
      for (meters_t x = 100.0f * u::m; x <= 1400.0f * u::m; x += 10.0f * u::m) {
        r.points.push_back (plan_position (x, z));
        r.heights.push_back (
          terrain::surface_elevation_point (45.0f * mp_units::si::metre));
      }
      r.bridges.push_back ({ .first = 10, .last = 16 });
      return r;
    };
  network.roads = {
    make_way (
      terrain::Road::Kind::Road, terrain::WayTier::Highway, 300.0f * u::m),
    make_way (
      terrain::Road::Kind::Road, terrain::WayTier::CountryRoad, 600.0f * u::m),
    make_way (
      terrain::Road::Kind::Road, terrain::WayTier::ForestTrack, 900.0f * u::m),
    // The track on top of the highway shares its structure and rails.
    make_way (
      terrain::Road::Kind::Road, terrain::WayTier::ForestTrack, 301.0f * u::m),
    make_way (
      terrain::Road::Kind::Footpath, terrain::WayTier::Trail, 1200.0f * u::m),
  };
  network.roads[1].culverts.push_back ({
    .at = 40,
    .invert = terrain::surface_elevation_point (42.0f * u::m),
    .diameter = 1.1f * u::m,
  });
  const terrain::RoadSurface road_surface (
    network,
    plan_extent (2560.0f * u::m, 2560.0f * u::m),
    terrain::RoadFormation {});

  // Wet mire patch across x in [500, 720] along the trail.
  const auto is_bog = [] (plan_position_t p) {
    const meters_t x = x_of (p);
    const meters_t z = z_of (p);
    return x >= 500.0f * u::m && x <= 720.0f * u::m &&
           abs (z - 1200.0f * u::m) < 40.0f * u::m;
  };

  test::RecordingRenderer renderer;
  BridgeSurface bridges;
  bridges.rebuild (renderer, surface, network, road_surface);
  bridges.lay_boardwalks (renderer, surface, network, is_bog, {});

  MOPPE_CHECK (bridges.bridge_count () == 4);
  MOPPE_CHECK (bridges.boardwalk_count () == 1);
  MOPPE_CHECK (bridges.culvert_count () == 1);
  std::vector<render::GroundContact> foundations;
  const auto nearby = [&] (position_t eye) {
    foundations.clear ();
    bridges.ground_contacts (foundations, eye);
    for (const auto& c : foundations) {
      MOPPE_CHECK (c.kind == render::GroundContact::Kind::footing);
      MOPPE_CHECK (c.half_length > meters_t {} && c.radius > meters_t {});
      MOPPE_CHECK (abs (x_of (eye) - x_of (c.at)) < 32.f * u::m);
      MOPPE_CHECK (abs (z_of (eye) - z_of (c.at)) < 32.f * u::m);
      if (c.radius > .1f * u::m)
        MOPPE_CHECK (y_of (c.at) < 45.f * u::m);
    }
    return std::ranges::count_if (
      foundations, [] (const auto& c) { return c.radius > .1f * u::m; });
  };
  // A wall across the full width of the approach, the wing walls that
  // flare back from it into the bank, and two piers.
  const auto west = nearby (position ({ 200, 45, 300 }));
  MOPPE_CHECK (west == 5);
  MOPPE_CHECK (foundations.size () == 7); // plus both verge posts
  MOPPE_CHECK (nearby (position ({ 2760, 45, -2260 })) == west);
  // The head and both wings of each outlet stand on the same soil.
  MOPPE_CHECK (nearby (position ({ 500, 42, 600 })) == 6);
  MOPPE_CHECK (nearby (position ({ 800, 42, 600 })) == 0);
  // Highway snow poles + milestones, country road milestone, and trail blazes.
  MOPPE_CHECK (bridges.furniture_count () >= 3);

  // Standing beside a blaze on a long straight, the first stake
  // in its batch can already be out of sight.
  network.roads = { network.roads.back () };
  network.roads.front ().bridges.clear ();
  const terrain::RoadSurface path (
    network, plan_extent (2560.f * u::m, 2560.f * u::m), {});
  bridges.rebuild (renderer, surface, network, path);
  MOPPE_CHECK (nearby (position ({ 200, 45, 300 })) == 0);
  MOPPE_CHECK (foundations.empty ());
  bridges.draw (renderer, position (Vec3 (450, 40, 1200)));
  MOPPE_CHECK (renderer.meshes_drawn > 0);
}

MOPPE_TEST (the_boardwalk_stops_and_resumes_at_a_yard_between_trail_samples) {
  // One coarse edge straddles the seam. Neither sample lands in the yard.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    17, 17, spatial_extent_in_metres (Vec3 (1024, 0, 1024))));
  terrain::RoadNetwork network;
  network.roads.push_back (
    { .kind = terrain::Road::Kind::Footpath,
      .points = { plan_position (964.f, 500.f), plan_position (1084.f, 500.f) },
      .tier = terrain::WayTier::FaintPath });
  PlacesPlan sites;
  sites.period = plan_extent (1024.f * u::m, 1024.f * u::m);
  const position_t yard = position (Vec3 (0, 0, 500));
  sites.clearings.push_back ({ yard, 12.f * u::m });
  sites.index_footprints ();
  const terrain::RoadSurface roads (
    network, sites.period, terrain::RoadFormation {});

  struct Record : test::RecordingRenderer {
    struct Deck : render::Mesh {
      std::vector<Vec3> corners;
    };
    bool west = false, east = false;
    render::MeshPtr create_mesh (const render::DrawList& dl) override {
      auto mesh = std::make_shared<Deck> ();
      for (const auto& v : dl.vertices ())
        mesh->corners.emplace_back (v.px, v.py, v.pz);
      return mesh;
    }
    void
    draw_mesh (const render::Mesh& mesh, const Mat4& m, uint64_t) override {
      const auto& corners = static_cast<const Deck&> (mesh).corners;
      MOPPE_CHECK (!corners.empty ());
      const bool left = m.transform_point (corners.front ())[0] < 0.f;
      for (const auto& v : corners) {
        const auto x = m.transform_point (v)[0] * u::m;
        MOPPE_CHECK (left ? x <= -12.f * u::m : x >= 12.f * u::m);
        west |= x < -55.f * u::m;
        east |= x > 55.f * u::m;
      }
    }
  } renderer;
  BridgeSurface bridges;
  const auto wet = [] (plan_position_t) { return true; };
  bridges.rebuild (renderer, surface, network, roads);
  bridges.lay_boardwalks (
    renderer, surface, network, wet, [&] (plan_position_t p) {
      return cleared (sites, at_height (p, meters_t {}));
    });
  MOPPE_CHECK (bridges.boardwalk_count () == 2);
  bridges.draw (renderer, yard);
  MOPPE_CHECK (renderer.west && renderer.east);

  bridges.lay_boardwalks (renderer, surface, network, wet, wet);
  MOPPE_CHECK (bridges.boardwalk_count () == 0);
}

MOPPE_TEST (a_gateway_straddles_only_the_connected_formed_trail) {
  for (const bool reverse : { false, true }) {
    auto ground = places_test_country ();
    ground.period = plan_extent (10000.f * u::m, 10000.f * u::m);
    const auto start =
      reverse ? plan_position (9700.f, 7150.f) : plan_position (3250.f, 5440.f);
    const auto out =
      plan_unit_direction (reverse ? Vec2 (-.6f, .8f) : Vec2 (1.f, 0.f));
    const auto side = spatial::left_of (out);
    const auto end = start + along (out, 40.f * u::m);
    terrain::RouteGraph graph;
    graph.places.push_back (
      { .kind = terrain::PlaceKind::Trailhead, .at = start, .node = 1 });
    auto& way = graph.ways.emplace_back ();
    way.tier = terrain::WayTier::Trail;
    way.from = reverse ? 2 : 1;
    way.to = reverse ? 1 : 2;
    way.points = { start, end };
    if (reverse)
      std::ranges::reverse (way.points);
    terrain::RoadNetwork network;
    network.roads.push_back ({ .kind = terrain::Road::Kind::Footpath,
                               .points = way.points,
                               .tier = way.tier });
    const terrain::RoadSurface roads (network, ground.period, {});
    ground.roads = &roads;
    // A marker on one verge rules out the first stretch. The kiosk is
    // on the opposite side, facing independently of the tread.
    Fingerpost sign;
    sign.at = start + along (out, 9.f * u::m) + along (side, 1.f * u::m);
    const auto kiosk =
      at_height (start - along (side, 7.f * u::m), 81.f * u::m);
    const auto fit = [&] {
      ConvivialPlacesPlan site;
      site.period = ground.period;
      site.props.push_back ({ .kind = ConvivialPropKind::Trailhead,
                              .at = kiosk,
                              .route_place = 0 });
      PlacesPlan places;
      places.period = ground.period;
      append_convivial_clearings (site, places);
      fit_trail_arches (site, places, graph, network, ground, { &sign, 1 });
      const auto& arch = site.props.front ().trail_arch;
      MOPPE_CHECK (site.props.front ().at == kiosk);
      MOPPE_CHECK (places.clearings.size () == (arch ? 2 : 1));
      if (arch)
        MOPPE_CHECK (plan (places.clearings.back ().centre) == arch->at);
      return site;
    };
    const auto site = fit ();
    const auto& arch = site.props.front ().trail_arch;
    MOPPE_CHECK (arch.has_value ());
    MOPPE_CHECK_NEAR (
      meters_value (roads.nearest (arch->at).across), 0.f, .002f);
    MOPPE_CHECK (hypot (arch->at - start) > 12.f * u::m);
    test::RecordingRenderer renderer;
    ConvivialPlacesLandscape view;
    view.rebuild (renderer, site, graph, ground);
    for (const auto x : { -1.18f, 1.18f }) {
      const auto post = arch->at + along (side, x * u::m);
      MOPPE_CHECK (std::ranges::any_of (view.colliders (), [&] (const auto& t) {
        return hypot (plan (t.root) - post) < .002f * u::m;
      }));
    }
    ground.water = [=] (plan_position_t p) {
      const auto wet = dot (plan_value (p - start), plan_value (side)) > 1.f;
      return terrain::surface_elevation_point ((wet ? 82.f : 50.f) * u::m);
    };
    MOPPE_CHECK (!fit ().props.front ().trail_arch);
    ground.water = places_test_country ().water;
    graph.places.front ().node = 3;
    MOPPE_CHECK (!fit ().props.front ().trail_arch);
    graph.places.front ().node = 1;
    // A connected trail that still shares the carriageway has no portal.
    network.roads.push_back (
      { .kind = terrain::Road::Kind::Road,
        .points = { start, end + along (side, 2.f * u::m) } });
    const terrain::RoadSurface shared (network, ground.period, {});
    ground.roads = &shared;
    MOPPE_CHECK (!fit ().props.front ().trail_arch);
  }
}

MOPPE_TEST (convivial_bench_shelter_kiosk_interactions_and_dusk_lanterns) {
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (10.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);

  WorldParams world;
  world.map_size = spatial_extent_in_metres (Vec3 (256, 40, 256));
  world.resolution = 129;
  world.water_level = 0.0f * u::m;

  ConvivialPlacesPlan convivial;
  convivial.period = plan_extent (256.0f * u::m, 256.0f * u::m);
  const direction_t north = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  convivial.props.push_back ({ .kind = ConvivialPropKind::ViewBench,
                               .at = position (Vec3 (50.0f, 10.0f, 50.0f)),
                               .forward = north });
  convivial.props.push_back ({ .kind = ConvivialPropKind::Campsite,
                               .at = position (Vec3 (80.0f, 10.0f, 50.0f)),
                               .forward = north });
  convivial.props.push_back ({ .kind = ConvivialPropKind::Trailhead,
                               .at = position (Vec3 (100.0f, 10.0f, 50.0f)),
                               .forward = north,
                               .title = "Sjöbyn" });
  convivial.props.push_back ({ .kind = ConvivialPropKind::Fountain,
                               .at = position (Vec3 (120.0f, 10.0f, 50.0f)),
                               .forward = north });

  GameSession session (world, surface);
  session.start_on_foot ();
  Surroundings around;
  around.world = &world;
  around.surface = &surface;
  around.convivial = &convivial;
  around.day_pace = 0.05f * u::h / u::s;
  around.day_turning = true;

  const auto has_verb = [&] (Affordance::Verb v) {
    for (const Affordance& a : affordances (session, surface, &around))
      if (a.verb == v && a.button == Button::use)
        return true;
    return false;
  };

  // The footboard carries the boots, even when the terrain reading
  // under the middle of the bench differs by a whole step.
  {
    auto& seat = convivial.props.front ();
    seat.at = position (Vec3 (50, 10.15f, 50));
    session.walker ().spawn (position (Vec3 (50, 10, 51)), north);
    const auto bare = bench_at_hand (session, around);
    MOPPE_CHECK (bare && y_of (bare->seat) == 10.f * u::m);
    seat.has_footboard = true;
    const auto level = bench_at_hand (session, around);
    MOPPE_CHECK (level && level->seat == seat.at);
    PlacesPlan lane;
    lane.period = convivial.period;
    auto day = std::make_shared<MarketDay> ();
    day->neighbours.emplace_back ().bench = SiteFrame { seat.at, north };
    lane.market = day;
    around.places = &lane;
    InputFrame sit;
    sit.use = true;
    press_buttons (session, surface, &around, sit);
    MOPPE_CHECK (session.logic ().m_camp.resting);
    MOPPE_CHECK (session.logic ().m_camp.gaze_pitch < inclination_t {});
    session.logic ().m_camp = {};
    around.places = nullptr;
    seat.at = bare->seat;
    seat.has_footboard = false;
  }

  // On a curved bench the same action can lead to different views.
  // The seat stays level across the slope.
  PlacesPlan grove;
  grove.period = convivial.period;
  grove.tree_bench = TreeBench {
    .root = position (Vec3 (16.f, 10.1f, 16.f)),
    .bark = .1f * u::m,
    .opening = north,
    .first = 3,
    .last = 33,
  };
  around.places = &grove;
  for (int j : { 9, 18, 27 }) {
    const auto& bench = *grove.tree_bench;
    const auto feet =
      spatial::moved (bench.seat (j), bench.at (j), 1.24f * u::m);
    session.walker ().spawn (feet, north);
    const auto offer = bench_at_hand (session, around);
    MOPPE_CHECK (offer.has_value ());
    MOPPE_CHECK (offer->seat == bench.seat (j));
    MOPPE_CHECK (offer->forward == bench.at (j));
    MOPPE_CHECK (offer->return_spot == feet);
  }
  around.places = nullptr;

  // 1. Sit on a ViewBench, pass time with forward input, then stand up.
  session.walker ().spawn (position (Vec3 (50.0f, 10.0f, 51.0f)), north);
  MOPPE_CHECK (has_verb (Affordance::Verb::sit_bench));
  InputFrame press;
  press.use = true;
  press_buttons (session, surface, &around, press);
  MOPPE_CHECK (session.logic ().m_camp.resting);
  MOPPE_CHECK (session.logic ().m_camp.place_rest.kind ==
               PlaceRest::Kind::bench);
  MOPPE_CHECK (session.logic ().m_camp.gaze_pitch > inclination_t {});
  for (int i = 0; i < 60; ++i) {
    InputFrame hold;
    hold.drive = 1.0f * control_signal[one];
    session.logic ().m_total_time += (1.0 / 30.0) * si::second;
    tend_by_hand (session, around, hold, (1.0f / 30.0f) * u::s);
  }
  MOPPE_CHECK (session.logic ().m_day_haste > 10.0f * scale_factor[one]);
  InputFrame stand;
  stand.use = true;
  press_buttons (session, surface, &around, stand);
  MOPPE_CHECK (!session.logic ().m_camp.resting);
  // Clear ease-out window.
  session.logic ().m_total_time += 2.0 * si::second;
  InputFrame idle;
  tend_by_hand (session, around, idle, 0.1f * u::s);

  // The new action only uses the fire button at a settled fireside
  // bench. Leave ordinary fires, filtered drinking water and supper alone.
  {
    auto& logic = session.logic ();
    auto& camp = logic.m_camp;
    auto& bottle = logic.m_canteen;
    const auto ring = convivial.props[1].at;
    bottle.state = Canteen::State::raw;
    light_fire (session, ring);
    logic.m_total_time += 4.0 * si::second;
    MOPPE_CHECK (!can_steam_stones (session));
    session.walker ().spawn (position (Vec3 (80.f, 10.f, 51.17f)), north);
    InputFrame sit;
    sit.use = true;
    press_buttons (session, surface, &around, sit);
    MOPPE_CHECK (camp.resting && camp.place_rest.fireside);
    MOPPE_CHECK (!can_steam_stones (session));
    logic.m_total_time += 1.0 * si::second;
    MOPPE_CHECK (!can_steam_stones (session));
    logic.m_total_time += 1.2 * si::second;
    MOPPE_CHECK (can_steam_stones (session));
    MOPPE_CHECK (has_verb (Affordance::Verb::get_up));
    const auto offers = affordances (session, surface, &around);
    MOPPE_CHECK (offers.front ().verb == Affordance::Verb::steam_stones);
    MOPPE_CHECK (offers.front ().button == Button::fire);
    bottle.state = Canteen::State::filtered;
    perform (session, surface, &around, offers.front ());
    MOPPE_CHECK (bottle.state == Canteen::State::filtered);
    bottle.state = Canteen::State::raw;
    camp.pan.on = true;
    MOPPE_CHECK (!can_steam_stones (session));
    camp.pan.on = false;
    InputFrame pour;
    pour.light_fire = true;
    press_buttons (session, surface, &around, pour);
    MOPPE_CHECK (camp.fire && bottle.state == Canteen::State::empty);
    MOPPE_CHECK (!in_steam (camp, logic.m_total_time));
    // Rising before the pour returns the reserved water. The release
    // time itself is kept for the arm returning to the hip.
    logic.m_total_time += .5 * si::second;
    const auto interrupted = camp.steam_time;
    stand.use = true;
    press_buttons (session, surface, &around, stand);
    MOPPE_CHECK (!camp.steam_contact && camp.steam_time == interrupted);
    MOPPE_CHECK (bottle.state == Canteen::State::raw);
    logic.m_total_time += 1.0 * si::second;
    MOPPE_CHECK (!in_steam (camp, logic.m_total_time));
    const auto rising = place_rest_load (camp, logic.m_total_time);
    MOPPE_CHECK (rising > .3f * proportion[one] &&
                 rising < .6f * proportion[one]);
    sit.use = true;
    press_buttons (session, surface, &around, sit);
    MOPPE_CHECK (place_rest_load (camp, logic.m_total_time) == rising);
    logic.m_total_time += 2.2 * si::second;
    pour.light_fire = true;
    press_buttons (session, surface, &around, pour);
    MOPPE_CHECK (camp.steam_contact && bottle.state == Canteen::State::empty);
    logic.m_total_time += 1.1 * si::second;
    MOPPE_CHECK (in_steam (camp, logic.m_total_time));
    const auto start = camp.steam_time;
    perform (session, surface, &around, offers.front ());
    MOPPE_CHECK (camp.steam_time == start);
    MOPPE_CHECK (!in_steam (camp, start + 10.1 * si::second));
    stand.use = true;
    press_buttons (session, surface, &around, stand);
    MOPPE_CHECK (!in_steam (camp, logic.m_total_time));
    MOPPE_CHECK (!camp.resting);
    MOPPE_CHECK (camp.steam_contact && bottle.state == Canteen::State::empty);
    douse_fire (session);
    logic.m_total_time += 2.0 * si::second;
    tend_by_hand (session, around, idle, .1f * u::s);
  }

  {
    PlacesPlan cottages;
    cottages.period = convivial.period;
    cottages.farms.push_back (
      { .buildings = { { .kind = Building::Kind::house,
                         .at = position (Vec3 (48, 9.36f, 48)),
                         .forward = north } } });
    cottages.index_footprints ();
    auto home = around;
    home.places = &cottages;
    const auto porch = position (Vec3 (47.1f, 10, 51.4f));
    const auto roofs = weather_roofs (cottages, porch);
    MOPPE_CHECK (roofs[0].half_width == 1.53f * u::m);
    MOPPE_CHECK (roofs[1].half_width == 3.17f * u::m);
    home.convivial = nullptr;
    auto& logic = session.logic ();
    session.walker ().spawn (position (Vec3 (46, 10, 45.4f)), north);
    MOPPE_CHECK (!shelter_at_hand (session, home));
    session.walker ().spawn (position (Vec3 (46, 10, 47.7f)), north);
    InputFrame use;
    use.use = true;
    press_buttons (session, surface, &home, use);
    MOPPE_CHECK (logic.m_camp.place_rest.cottage);
    logic.m_total_time += 3.5 * si::second;
    MOPPE_CHECK (logic.m_camp.asleep (logic.m_total_time));
    use.use = true;
    press_buttons (session, surface, &home, use);
    MOPPE_CHECK (!logic.m_camp.resting);
    cottages.farms.front ().ruined = true;
    MOPPE_CHECK (weather_roofs (cottages, porch)[0].half_width == meters_t {});
    MOPPE_CHECK (!shelter_at_hand (session, home));
  }

  // 2. Rest inside a Campsite vindskydd shelter and let hours glide forward.
  session.walker ().spawn (position (Vec3 (80.0f, 10.0f, 47.6f)), north);
  MOPPE_CHECK (has_verb (Affordance::Verb::rest_shelter));
  InputFrame rest_in;
  rest_in.use = true;
  press_buttons (session, surface, &around, rest_in);
  MOPPE_CHECK (session.logic ().m_camp.resting);
  MOPPE_CHECK (session.logic ().m_camp.place_rest.kind ==
               PlaceRest::Kind::shelter);
  for (int i = 0; i < 150; ++i) {
    InputFrame calm;
    session.logic ().m_total_time += (1.0 / 30.0) * si::second;
    tend_by_hand (session, around, calm, (1.0f / 30.0f) * u::s);
  }
  MOPPE_CHECK (session.logic ().m_day_haste > 5.0f * scale_factor[one]);
  InputFrame rise;
  rise.use = true;
  press_buttons (session, surface, &around, rise);
  MOPPE_CHECK (!session.logic ().m_camp.resting);

  // 3. Inspect a Trailhead kiosk to request the near survey map.
  session.walker ().spawn (position (Vec3 (100.0f, 10.0f, 51.5f)), north);
  MOPPE_CHECK (has_verb (Affordance::Verb::read_kiosk));
  InputFrame inspect;
  inspect.use = true;
  press_buttons (session, surface, &around, inspect);
  MOPPE_CHECK (session.logic ().m_camp.kiosk_map_requested);

  // 4. Articulated seated bench & reclined shelter poses stay grounded.
  const AvatarSkeleton seated =
    pose_place_rest ({ .kind = PlaceRest::Kind::bench,
                       .seat = position (Vec3 (50.0f, 10.0f, 50.0f)),
                       .forward = north },
                     0.2f * u::rad,
                     0.05f * inclination[u::rad],
                     5.0f * u::s);
  MOPPE_CHECK (y_of (seated.head) > y_of (seated.pelvis) + 0.45f * u::m);
  MOPPE_CHECK (z_of (seated.ankle[0]) > z_of (seated.pelvis) + 0.25f * u::m);
  const AvatarSkeleton sheltered =
    pose_place_rest ({ .kind = PlaceRest::Kind::shelter,
                       .seat = position (Vec3 (80.0f, 10.36f, 47.45f)),
                       .forward = north },
                     0.0f * u::rad,
                     0.1f * inclination[u::rad],
                     5.0f * u::s);
  MOPPE_CHECK (z_of (sheltered.ankle[0]) >
               z_of (sheltered.pelvis) + 0.60f * u::m);

  // 5. Dusk lanterns: 2 flanking the Fountain, 1 on the Trailhead eave, and
  // 1 under the Campsite vindskydd ridge beam.
  const PlaceGround ground {
    .ground =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (10.0f * u::m);
      },
    .water =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (0.0f * u::m);
      },
    .sea = [] (plan_position_t) { return false; },
    .current =
      [] (plan_position_t) {
        return Vec3 () * terrain::water_velocity[u::m / u::s];
      },
  };
  struct FountainRecorder : test::RecordingRenderer {
    std::vector<position_t> origins;
    void draw_waterfalls (const render::Mesh&, const Mat4& model) override {
      origins.push_back (position (model.transform_point (Vec3 (0, 0, 0))));
    }
  } renderer;
  ConvivialPlacesLandscape landscape;
  terrain::RouteGraph empty_routes;
  landscape.rebuild (renderer, convivial, empty_routes, ground);
  MOPPE_CHECK (landscape.lantern_bulbs ().size () == 4);
  landscape.draw_glows (renderer,
                        position (Vec3 (120.0f, 12.0f, 45.0f)),
                        0.20f * proportion[one],
                        10.0f * u::s);

  // The water follows the basin across the world seam, and disappears
  // at a distance even while the stonework is still in range.
  landscape.draw_water (renderer, position (Vec3 (0, 12, 50)));
  MOPPE_CHECK (renderer.origins.empty ());
  landscape.draw_water (renderer, position (Vec3 (375, 12, 45)));
  MOPPE_CHECK (renderer.origins.size () == 1);
  const displacement_t error =
    renderer.origins.front () - position (Vec3 (376, 10, 50));
  MOPPE_CHECK (dot (error, error) < .0001f * u::m * u::m);
}

MOPPE_TEST (settled_campsite_shelter_moves_its_deck_and_walls_with_the_ground) {
  // The campsite's vindskydd stands on a 10 m plain; the fine terrain then
  // finds the plain at 8 m and the shelter settles onto it.
  const auto plain = [] (float metres) {
    return PlaceGround {
      .ground =
        [metres] (plan_position_t) {
          return terrain::surface_elevation_point (metres * u::m);
        },
      .water =
        [] (plan_position_t) {
          return terrain::surface_elevation_point (0.0f * u::m);
        },
      .sea = [] (plan_position_t) { return false; },
      .current =
        [] (plan_position_t) {
          return Vec3 () * terrain::water_velocity[u::m / u::s];
        },
    };
  };
  ConvivialPlacesPlan convivial;
  convivial.period = plan_extent (256.0f * u::m, 256.0f * u::m);
  convivial.props.push_back (
    { .kind = ConvivialPropKind::Campsite,
      .at = position (Vec3 (80.0f, 10.0f, 50.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)) });
  test::RecordingRenderer renderer;
  ConvivialPlacesLandscape landscape;
  terrain::RouteGraph empty_routes;
  landscape.rebuild (renderer, convivial, empty_routes, plain (10.0f));

  // A platform's slab elsewhere, published by another owner.
  mov::TrunkField field;
  field.set_trunks ({}, convivial.period);
  const std::array<mov::SolidBox, 1> platform { mov::SolidBox {
    .center = position (Vec3 (120.0f, 9.0f, 50.0f)),
    .half_extents = spatial_extent_in_metres (Vec3 (2.0f, 0.5f, 2.0f)),
    .walkable_floor = true } };
  field.append_boxes (platform);
  landscape.publish_colliders (field, 7);
  const std::uint64_t published = field.box_revision ();
  field.focus (position (Vec3 (80.0f, 10.0f, 50.0f)));

  // The sleeping deck's top, under a ball dropped from beneath the roof.
  const auto deck_top = [&] (float plain_height) {
    const mov::GroundHit hit =
      field.cast_down (position (Vec3 (80.0f, plain_height + 1.0f, 47.5f)),
                       0.2f * u::m,
                       2.0f * u::m);
    return hit.hit ? y_of (hit.point) : -1.0f * u::m;
  };
  const meters_t raised = deck_top (10.0f);
  MOPPE_CHECK (raised > 10.1f * u::m && raised < 10.5f * u::m);

  MOPPE_CHECK (landscape.settle (plain (8.0f), &renderer));
  landscape.publish_colliders (field, 7);
  MOPPE_CHECK (field.box_revision () != published);
  MOPPE_CHECK_NEAR (meters_value (deck_top (8.0f) - raised), -2.0f, 0.01f);
  MOPPE_CHECK (
    field.gather_boxes (position (Vec3 (80.0f, 0.0f, 50.0f)), 10.0f * u::m)
      .size () == landscape.box_colliders ().size ());

  // Walking in from the open side, between the posts (trunks, which
  // already followed): up onto the deck, until the head meets the roof.
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  std::ranges::fill (
    spatial::get<terrain::surface_elevation> (surface),
    terrain::surface_elevation_point (8.0f * mp_units::si::metre));
  map::rebuild_geometry (surface);
  mov::Character body;
  // In winter walk through the narrower bunker door, off the fire ring.
  const bool bunker = play_season () == Season::Winter;
  body.spawn (position (Vec3 (bunker ? 80.32f : 80.82f, 8.0f, 50.5f)));
  const mov::CharacterIntent inward {
    .wish_velocity = quantity_cast<isq::velocity> (
      displacement (Vec3 (0.0f, 0.0f, -1.2f)) / (1.0f * u::s)),
  };
  for (int i = 0; i < 6 * 120; ++i)
    body.step ((1.0f / 120.0f) * u::s, inward, surface, &field);
  const Vec3 feet = position_value (body.position ());
  MOPPE_CHECK (body.grounded ());
  MOPPE_CHECK_NEAR (feet[1], meters_value (raised) - 2.0f, 0.03f);
  if (bunker)
    MOPPE_CHECK (feet[2] > 46.82f && feet[2] < 47.55f);
  else
    MOPPE_CHECK (feet[2] > 47.5f && feet[2] < 48.56f);
  // And the back wall stands at head height on the new ground.
  MOPPE_CHECK (field
                 .collide (position (Vec3 (80.7f, 8.5f, 46.62f)),
                           position (Vec3 (80.7f, 9.0f, 46.62f)),
                           0.2f * u::m)
                 .hit);

  // The platform's slab stayed where its owner put it.
  field.focus (position (Vec3 (120.0f, 10.0f, 50.0f)));
  const mov::GroundHit slab = field.cast_down (
    position (Vec3 (120.0f, 12.0f, 50.0f)), 0.2f * u::m, 6.0f * u::m);
  MOPPE_CHECK (slab.hit);
  MOPPE_CHECK_NEAR (meters_value (y_of (slab.point)), 9.5f, 0.02f);
}

MOPPE_TEST (settled_props_only_read_changed_tiles_and_move_affected_text) {
  struct Recorder : test::TextRenderer {
    int uploads = 0;
    render::WorldTextPtr create_world_text (const render::TextList&) override {
      ++uploads;
      return {};
    }
  } renderer;
  const terrain::TerrainDomain domain (512, 512, 1.f * u::m, 1.f * u::m);
  using Snapshot = terrain::FineTerrainSnapshot;
  Snapshot window (domain);
  window.has_origin = true;
  window.tiles_x = window.tiles_z = window.window_x = window.window_z = 8;
  const auto tile =
    std::make_shared<const std::vector<terrain::SurfaceElevation>> (
      Snapshot::tile_fine * Snapshot::tile_fine,
      terrain::surface_elevation_point (10.f * u::m));
  PlaceGround ground;
  int reads = 0;
  auto bench = 10.f * u::m;
  auto plaque = 10.f * u::m;
  ground.ground = [&] (plan_position_t at) {
    ++reads;
    const auto x = x_of (at);
    return terrain::surface_elevation_point (x < 64.f * u::m     ? bench
                                             : x == 160.f * u::m ? 10.f * u::m
                                                                 : plaque);
  };
  const auto update = [&] (int x) {
    window.slots[x] = { x, 0, tile, ++window.revision };
    ground.refinement = std::make_shared<const Snapshot> (window);
    reads = 0;
  };
  ConvivialPlacesPlan plan;
  plan.period = plan_extent (domain.period_x (), domain.period_z ());
  plan.props.push_back ({ .kind = ConvivialPropKind::ViewBench,
                          .at = position (Vec3 (32, 10, 32)) });
  plan.props.push_back ({ .kind = ConvivialPropKind::Cairn,
                          .at = position (Vec3 (160, 10, 32)),
                          .title = "Fjäll" });
  ConvivialPlacesLandscape landscape;
  update (0);
  landscape.rebuild (renderer, plan, terrain::RouteGraph {}, ground);
  MOPPE_CHECK (renderer.uploads == 1);

  update (7);
  MOPPE_CHECK (!landscape.settle (ground, &renderer));
  MOPPE_CHECK (reads == 0);
  bench = 9.f * u::m;
  update (0);
  MOPPE_CHECK (landscape.settle (ground, &renderer));
  MOPPE_CHECK (reads == 1 && renderer.uploads == 1);

  // The plaque can move independently of the cairn it describes.
  plaque = 11.f * u::m;
  update (2);
  MOPPE_CHECK (landscape.settle (ground));
  MOPPE_CHECK (reads == 2 && renderer.uploads == 1);
  MOPPE_CHECK (!landscape.settle (ground, &renderer));
  MOPPE_CHECK (renderer.uploads == 2);
}

MOPPE_TEST (trailhead_base_anchors_thematic_homes_to_route_graph) {
  const PlaceGround ground {
    .ground =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (60.0f * u::m);
      },
    .water =
      [] (plan_position_t) {
        return terrain::surface_elevation_point (40.0f * u::m);
      },
    .sea = [] (plan_position_t) { return false; },
    .current =
      [] (plan_position_t) {
        return Vec3 () * terrain::water_velocity[u::m / u::s];
      },
    .forest = [] (plan_position_t) { return 0.4f * map::forest_cover[one]; },
    .sea_level = terrain::surface_elevation_point (40.0f * u::m),
    .period = plan_extent (4000.0f * u::m, 4000.0f * u::m),
  };

  terrain::RouteGraph routes;
  routes.places.push_back ({
    .kind = terrain::PlaceKind::Village,
    .at = plan_position (2600.0f * u::m, 2000.0f * u::m),
  });
  routes.places.push_back ({
    .kind = terrain::PlaceKind::Meadow,
    .at = plan_position (2000.0f * u::m, 2700.0f * u::m),
  });
  routes.places.push_back ({
    .kind = terrain::PlaceKind::Campsite,
    .at = plan_position (1300.0f * u::m, 2000.0f * u::m),
  });
  terrain::RouteWay track;
  track.tier = terrain::WayTier::ForestTrack;
  for (int i = 0; i <= 8; ++i)
    track.points.push_back (plan_position (
      (1500.0f + static_cast<float> (i) * 40.0f) * u::m, 1550.0f * u::m));
  routes.ways.push_back (std::move (track));

  const position_t spawn = position (Vec3 (2000.0f, 60.0f, 2000.0f));
  const TrailheadBasePlan base =
    plan_trailhead_base (ground,
                         spawn,
                         unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
                         {},
                         nullptr,
                         &routes);

  MOPPE_CHECK (base.runway.valid);
  MOPPE_CHECK (base.has_logging_spot);
  MOPPE_CHECK (base.has_monster_spot);
  // Runway stays clear of the RouteGraph Village square.
  const meters_t rw_to_village =
    hypot (plan (base.runway.start) - routes.places[0].at);
  MOPPE_CHECK (rw_to_village > 40.0f * u::m);
  // Logging landing anchors near the ForestTrack way (y = 1550 m).
  MOPPE_CHECK (abs (z_of (plan (base.logging_spot)) - 1550.0f * u::m) <
               80.0f * u::m);
  // Highland bowl anchors near the RouteGraph Meadow (2000, 2700).
  MOPPE_CHECK (hypot (plan (base.monster_spot) - routes.places[1].at) <
               120.0f * u::m);
}

MOPPE_TEST (nordic_village_square_craft_and_dusk_window_glows) {
  const PlaceGround ground {
    .ground =
      [] (plan_position_t p) {
        return x_of (p) >= 222.0f * u::m && z_of (p) <= 205.0f * u::m
                 ? terrain::surface_elevation_point (48.8f * u::m)
                 : terrain::surface_elevation_point (50.0f * u::m);
      },
    .water =
      [] (plan_position_t p) {
        return x_of (p) >= 222.0f * u::m && z_of (p) <= 205.0f * u::m
                 ? terrain::surface_elevation_point (50.2f * u::m)
                 : terrain::surface_elevation_point (10.0f * u::m);
      },
    .sea = [] (plan_position_t) { return false; },
    .current =
      [] (plan_position_t) {
        return Vec3 () * terrain::water_velocity[u::m / u::s];
      },
    .period = plan_extent (1000.0f * u::m, 1000.0f * u::m),
  };

  // Kept village cottage registers for dusk candlelit windows; ruined does not.
  PlacesPlan places;
  places.period = ground.period;
  places.farms.push_back (
    { .buildings = { { .kind = Building::Kind::house,
                       .at = position (Vec3 (200.0f, 50.0f, 200.0f)),
                       .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)) } },
      .kept = true,
      .ruined = false });
  places.farms.push_back (
    { .buildings = { { .kind = Building::Kind::house,
                       .at = position (Vec3 (260.0f, 50.0f, 200.0f)),
                       .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)) } },
      .kept = false,
      .ruined = true });
  places.stages.push_back ({
    .root = position (Vec3 (220.0f, 50.8f, 200.0f)),
    .out = unit_direction (Vec3 (1.0f, 0.0f, 0.0f)),
    .length = 10.0f * u::m,
    .deck = terrain::surface_elevation_point (50.8f * u::m),
    .half_width = 1.15f * u::m,
    .decay = 0.0f * proportion[one],
  });

  test::RecordingRenderer renderer;
  PlacesLandscape places_view;
  places_view.rebuild (renderer, places, ground);
  MOPPE_CHECK (places_view.lit_house_count () == 1);
  MOPPE_CHECK (places_view.harbor_lanterns ().size () == 1);
  MOPPE_CHECK (places_view.moored_boats ().size () == 1);
  places_view.draw (
    renderer, position (Vec3 (224.0f, 52.0f, 206.0f)), 12.0f * u::s, 1);
  places_view.cast_shadows (renderer, position (Vec3 (224.0f, 52.0f, 206.0f)));
  places_view.draw_window_glows (renderer,
                                 position (Vec3 (200.0f, 52.0f, 212.0f)),
                                 0.18f * proportion[one],
                                 12.0f * u::s);

  // Fountain square with Swedish ortnamnsskylt generates dry-stone wall box
  // colliders, lantern posts, flagpole, and twin entrance sign posts.
  ConvivialPlacesPlan convivial;
  convivial.period = ground.period;
  convivial.props.push_back (
    { .kind = ConvivialPropKind::Fountain,
      .at = position (Vec3 (200.0f, 50.0f, 210.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      .title = "Bäckby" });
  convivial.props.push_back (
    { .kind = ConvivialPropKind::ViewBench,
      .at = position (Vec3 (230.0f, 50.0f, 210.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      .has_overlook_deck = true });
  convivial.props.push_back (
    { .kind = ConvivialPropKind::ViewBench,
      .at = position (Vec3 (240.0f, 50.0f, 210.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      .has_picnic_table = true });
  convivial.props.push_back (
    { .kind = ConvivialPropKind::ViewBench,
      .at = position (Vec3 (275.0f, 50.0f, 210.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      .has_harbor_rack = true });
  convivial.props.push_back (
    { .kind = ConvivialPropKind::Trailhead,
      .at = position (Vec3 (260.0f, 50.0f, 210.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      .title = "Långvägen",
      .trail_arch = ConvivialProp::TrailArch {
        plan_position (263.f, 210.f), unit_direction (Vec3 (0, 0, 1)) } });
  convivial.props.push_back (
    { .kind = ConvivialPropKind::Cairn,
      .at = position (Vec3 (250.0f, 50.0f, 210.0f)),
      .forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      .title = "Storberget",
      .subtitle = "334 m ö.h." });
  ConvivialPlacesLandscape convivial_view;
  terrain::RouteGraph empty_routes;
  convivial_view.rebuild (renderer, convivial, empty_routes, ground);
  MOPPE_CHECK (convivial_view.lantern_bulbs ().size () == 3);
  // Fountain + walls + fence + mailboxes + 3 benches + railings + table +
  // racks.
  MOPPE_CHECK (convivial_view.box_colliders ().size () >= 13);
  // Fountain + lanterns + flagpole + sign posts + cairn + plaque + 2 arch
  // posts.
  MOPPE_CHECK (convivial_view.colliders ().size () >= 10);
  // Verify daytime chimney woodsmoke & fluttering vimpel render cleanly.
  places_view.draw_window_glows (renderer,
                                 position (Vec3 (200.0f, 52.0f, 212.0f)),
                                 0.95f * proportion[one],
                                 18.0f * u::s);
  convivial_view.draw (
    renderer, position (Vec3 (200.0f, 52.0f, 224.0f)), 100, 18.0f * u::s);
}

MOPPE_TEST (steam_rises_only_after_contact_and_clears_to_woodsmoke) {
  struct Plume : test::RecordingRenderer {
    meters_t height {};
    uint8_t opacity = 0;

    void draw_list (const render::DrawList& dl, uint64_t) override {
      for (const auto& run : dl.runs ())
        MOPPE_CHECK (run.state.blend && !run.state.depth_write);
      for (const auto& v : dl.vertices ()) {
        opacity = std::max (opacity, v.color.a);
        if (v.color.a)
          height = std::max (height, v.py * u::m);
      }
    }
  } plume;
  const auto stones = position (Vec3 (37343.8f, 111.95f, 35039.1f));
  const auto eye = position (Vec3 (37345.f, 113.f, 35041.f));
  const auto draw = [&] (Vapour kind, seconds_t time) {
    plume.height = {};
    plume.opacity = 0;
    draw_vapour (plume,
                 kind,
                 stones,
                 eye,
                 unit_direction (Vec3 (1, 0, 0)),
                 .5f * proportion[one],
                 time);
    return plume.opacity;
  };
  MOPPE_CHECK (draw (Vapour::steam, -.1f * u::s) == 0);
  const auto burst = draw (Vapour::steam, .6f * u::s);
  MOPPE_CHECK (plume.height > .5f * u::m && plume.height < 2.f * u::m);
  const auto trailing = draw (Vapour::steam, 2.f * u::s);
  MOPPE_CHECK (trailing > 0 && trailing < burst);
  MOPPE_CHECK (draw (Vapour::steam, 5.f * u::s) == 0);
  const auto smoke = draw (Vapour::smoke, 5.f * u::s);
  MOPPE_CHECK (smoke > 0 && smoke < burst);
}

MOPPE_TEST (clearing_rows_match_circles_across_seams) {
  PlacesPlan plan;
  plan.period = plan_extent (500.0f * u::m, 300.0f * u::m);
  plan.clearings.push_back ({ position (Vec3 (2, 0, 295)), 22.f * u::m });
  plan.clearings.push_back ({ position (Vec3 (300, 0, 32)), 12.f * u::m });
  auto indexed = plan;
  indexed.index_footprints ();
  for (int z = -350; z < 630; ++z)
    for (float x : { 0.f, 295.f, 490.f }) {
      const auto at = position (Vec3 (x, 0, float (z)));
      MOPPE_CHECK (cleared (indexed, at) == cleared (plan, at));
    }
}

MOPPE_TEST (
  the_first_open_berth_wins_even_when_the_coast_is_searched_in_batches) {
  const test::RoadFixture shore (
    [] (float x, float) { return (50.25f + .2f * (100.f - x)) * u::m; },
    256.f * u::m,
    128,
    50.f * u::m,
    60.f * u::m);
  GameSession session (shore.params, shore.generated.surface ());
  const PlacesPlan empty;
  const auto spawn = position (Vec3 (80.f, 54.25f, 100.f));
  Parking parking;
  const ParkingLot lot { session, shore.ground (), empty, shore.trunks, spawn };
  for (const bool outward : { false, true }) {
    parking.park_boat (lot, outward);
    const auto at = plan (session.boat ().position ());
    const auto expected =
      plan_position ((outward ? 109.f : 105.f) * u::m, 100.f * u::m);
    MOPPE_CHECK (length (at - expected) < .01f * u::m);
  }
}

MOPPE_TEST (trail_bridge_meets_both_banks_and_supports_the_walker_over_a_seam) {
  constexpr auto m = u::m;
  map::SurfaceGeometry surface (terrain::TerrainDomain (
    129, 129, spatial_extent_in_metres (Vec3 (256, 0, 256))));
  const auto field = terrain::surface_elevation_point (42.f * m);
  std::ranges::fill (spatial::get<terrain::surface_elevation> (surface), field);
  map::rebuild_geometry (surface);
  const auto period = plan_extent (256.f * m, 256.f * m);
  terrain::RoadNetwork network;
  auto& r = network.roads.emplace_back ();
  r.kind = terrain::Road::Kind::Footpath;
  r.tier = terrain::WayTier::Trail;
  for (int i = 0; i <= 8; ++i) {
    r.points.push_back (plan_position ((236 + 5 * i) * m, 128.f * m));
    r.heights.push_back (field);
  }
  const terrain::RoadSurface roads (network, period, {});
  const auto river = [] (plan_position_t q) -> std::optional<meters_t> {
    if (x_of (q) >= 246.f * u::m || x_of (q) <= 10.f * u::m)
      return 42.24f * u::m;
    return {};
  };
  test::RecordingRenderer renderer;
  BridgeSurface bridges;
  bridges.rebuild (renderer, surface, network, roads, river);
  MOPPE_CHECK (bridges.bridge_count () == 1);
  PlacesPlan places;
  places.period = period;
  places.footbridges = bridges.trail_bridges ();
  const auto support = [&] (plan_position_t q) { return floor_at (places, q); };
  const auto crossed = plan_position (0.f * m, 128.f * m);
  const auto high = support (crossed);
  MOPPE_CHECK (high && *high > field + 1.f * m);
  MOPPE_CHECK (support (plan_position (256.f * m, 128.f * m)) == high);
  MOPPE_CHECK (!support (plan_position (0.f * m, 128.7f * m)));
  MOPPE_CHECK (!support (plan_position (238.f * m, 128.f * m)));
  // A continuous incline, not a jump from the bank onto the deck.
  auto prev = field;
  for (int i = 0; i <= 320; ++i) {
    const auto at = plan_position ((240.f + i * .1f) * m, 128.f * m);
    auto h = support (at).value_or (field);
    MOPPE_CHECK (abs (h - prev) < .113f * m);
    prev = h;
  }
  mov::attach_floors (surface, support);
  const auto mesh = mov::mesh_contact (surface, crossed);
  const mov::WalkingGround ground (surface);
  const auto contact = ground.height (crossed);
  mov::attach_floors (surface, {});
  MOPPE_CHECK (mesh.height == contact && contact > 43.f * m);
  // A span already surveyed by the road builder gets no second deck.
  r.bridges.push_back ({ .first = 1, .last = 7 });
  const terrain::RoadSurface graded (network, period, {});
  bridges.rebuild (renderer, surface, network, graded, river);
  MOPPE_CHECK (!bridges.trail_bridges ()->floor (crossed));
  MOPPE_CHECK (support (crossed) == high);
}
