#include <moppe/game/fingerposts.hh>
#include <moppe/game/place_names.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

using namespace moppe;
using terrain::Road;
using terrain::RoadPlace;

namespace {
  // A cart road west to east with the trailhead 300 m west of a junction
  // and the landing 400 m east of it, and a footpath, long abandoned,
  // leaving the junction north for a sanctuary, its smoothed line ending
  // 15 m short of the road it was planned from.
  terrain::RoadNetwork tee () {
    terrain::RoadNetwork network;
    network.places = {
      { RoadPlace::Kind::Trailhead,
        plan_position (200.0f, 500.0f),
        terrain::surface_elevation_point (10.0f * u::m) },
      { RoadPlace::Kind::Landing,
        plan_position (900.0f, 500.0f),
        terrain::surface_elevation_point (1.0f * u::m) },
      { RoadPlace::Kind::Sanctuary,
        plan_position (500.0f, 150.0f),
        terrain::surface_elevation_point (80.0f * u::m) },
    };
    Road road;
    for (float x = 200.0f; x <= 900.0f; x += 50.0f)
      road.points.push_back (plan_position (x, 500.0f));
    Road path;
    path.kind = Road::Kind::Footpath;
    path.abandoned = 120.0f * moppe::astronomy::Julian_year;
    for (int i = 0; i <= 10; ++i)
      path.points.push_back (plan_position (500.0f, 485.0f - 33.5f * i));
    network.roads = { road, path };
    return network;
  }
}

MOPPE_TEST (fingerposts_point_each_way_to_the_places_it_leads_to) {
  const auto posts = game::plan_fingerposts (
    tee (), plan_extent (1000.0f * u::m, 1000.0f * u::m));
  MOPPE_CHECK (posts.size () == 1);
  const game::Fingerpost& post = posts.front ();
  MOPPE_CHECK_NEAR (plan_value (post.junction).x (), 500.0f, 1.0f);
  MOPPE_CHECK_NEAR (plan_value (post.junction).z (), 500.0f, 1.0f);
  // Off the tread, in the widest gap: south of the road.
  MOPPE_CHECK (plan_value (post.at).z () > 505.0f);
  MOPPE_CHECK (post.arms.size () == 3);
  int found = 0;
  for (const game::Fingerpost::Arm& arm : post.arms) {
    MOPPE_CHECK (arm.boards.size () == 1);
    const auto& board = arm.boards.front ();
    if (board.place == 0) {
      MOPPE_CHECK (plan_value (arm.direction).x () < -0.99f);
      MOPPE_CHECK_NEAR (meters_value (board.distance), 300.0f, 1.0f);
      MOPPE_CHECK (!arm.abandoned && arm.kind == Road::Kind::Road);
    } else if (board.place == 1) {
      MOPPE_CHECK (plan_value (arm.direction).x () > 0.99f);
      MOPPE_CHECK_NEAR (meters_value (board.distance), 400.0f, 1.0f);
    } else {
      MOPPE_CHECK (plan_value (arm.direction).z () < -0.99f);
      MOPPE_CHECK_NEAR (meters_value (board.distance), 335.0f, 1.0f);
      MOPPE_CHECK (arm.abandoned && arm.kind == Road::Kind::Footpath);
    }
    found |= 1 << board.place;
  }
  MOPPE_CHECK (found == 7);
}

MOPPE_TEST (fingerposts_join_across_both_seams_up_to_the_snap_distance) {
  auto roads = tee ();
  const auto period = plan_extent (1000.f * u::m, 1000.f * u::m);
  const auto shift = plan_position (500.f, 500.f) - plan_position (0.f, 0.f);
  for (auto& p : roads.places)
    p.at += shift;
  for (auto& p : roads.roads[0].points)
    p += shift;
  // The footpath approaches from the opposite copy of the world.
  auto& trail = roads.roads[1].points;
  for (auto& p : trail)
    p -= shift;
  trail.front () = plan_position (0.f, -39.95f);
  const auto posts = game::plan_fingerposts (roads, period);
  MOPPE_CHECK (posts.size () == 1);
  MOPPE_CHECK (posts.front ().arms.size () == 3);
  MOPPE_CHECK_NEAR (plan_value (posts.front ().junction).x (), 0.f, .01f);
  MOPPE_CHECK_NEAR (plan_value (posts.front ().junction).z (), 0.f, .01f);
  trail.front () = plan_position (0.f, -40.f);
  MOPPE_CHECK (game::plan_fingerposts (roads, period).empty ());
}

MOPPE_TEST (place_names_are_the_seeds_own_and_say_what_the_place_is) {
  terrain::RoadNetwork network;
  for (int i = 0; i < 30; ++i)
    network.places.push_back ({ RoadPlace::Kind::LakeOutlet });
  network.places.push_back ({ RoadPlace::Kind::Landing });
  const auto names = game::name_places (network, 123);
  MOPPE_CHECK (names == game::name_places (network, 123));
  MOPPE_CHECK (names != game::name_places (network, 124));
  MOPPE_CHECK (std::set<std::string> (names.begin (), names.end ()).size () ==
               names.size ());
  const auto ends = [] (const std::string& name, std::string_view end) {
    return name.size () > end.size () && name.ends_with (end);
  };
  for (int i = 0; i < 30; ++i)
    MOPPE_CHECK (ends (names[i], "kvarn") || ends (names[i], "fors") ||
                 ends (names[i], "forsen") || ends (names[i], "os") ||
                 ends (names[i], "ström"));
  const std::string& landing = names.back ();
  MOPPE_CHECK (ends (landing, "vik") || ends (landing, "viken") ||
               ends (landing, "hamn") || ends (landing, "näs") ||
               ends (landing, "sund") || ends (landing, "udden"));
  // A place keeps its name when another kind's places change.
  network.places.push_back ({ RoadPlace::Kind::Sanctuary });
  MOPPE_CHECK (game::name_places (network, 123)[0] == names[0]);
}

MOPPE_TEST (fingerpost_distance_rounds_cleanly_across_the_kilometre_boundary) {
  MOPPE_CHECK (game::fingerpost_distance (-15.0f * u::m) == "0 m");
  MOPPE_CHECK (game::fingerpost_distance (344.0f * u::m) == "340 m");
  MOPPE_CHECK (game::fingerpost_distance (994.0f * u::m) == "990 m");
  MOPPE_CHECK (game::fingerpost_distance (996.0f * u::m) == "1,0");
  MOPPE_CHECK (game::fingerpost_distance (1260.0f * u::m) == "1,3");
}
