#include <moppe/terrain/bilinear_ground.hh>
#include <moppe/terrain/pavement.hh>
#include <moppe/terrain/roadbed.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/trail.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace moppe;
using namespace moppe::terrain;

namespace {
  // Two kilometres of level country 10 m above the sea. The trailhead lies
  // between two long deep lakes, one each side of it (the second across the
  // torus's seam), and the sea lies beyond them both: the short ways there
  // cross a lake, and a road must go a long way round by the narrow gap at
  // the lakes' ends.
  constexpr std::size_t side = 100;
  constexpr float spacing = 20.0f;
  constexpr float sea_level = 50.0f;

  // The tests' plan extents, lengths, and ages, in metres and years.
  moppe::plan_extent_t square (float period) {
    return plan_extent (period * mp_units::si::metre,
                        period * mp_units::si::metre);
  }

  SurfaceElevation elevation (float metres) {
    return surface_elevation_point (metres * mp_units::si::metre);
  }

  float years (moppe::age_t age) {
    return age.numerical_value_in (moppe::astronomy::Julian_year);
  }

  float number (auto ratio) {
    return ratio.numerical_value_in (mp_units::one);
  }

  // The road surface's ground over a field at `field` metres, in metres.
  float ground_at (const RoadSurface& surface, float x, float z, float field) {
    return surface_elevation_value (
      surface.ground (plan_position (x, z), elevation (field)));
  }

  // The road before any wheel has worn it.
  float formed_at (const RoadSurface& surface,
                   plan_position_t at,
                   SurfaceElevation field) {
    return surface_elevation_value (
      surface.ground (at, field, RoadSurface::Bed::Formed));
  }

  // Shelving gently, so that only the depth of the water keeps a road out.
  float strip_depth (float across, float z) {
    const float along = std::min (z - 3.0f, 97.0f - z);
    return along < 0.0f
             ? 0.0f
             : 6.0f * std::clamp ((10.0f - across) / 3.0f, 0.0f, 1.0f) *
                 std::min (1.0f, along / 3.0f);
  }

  ElevationMap lake_country () {
    std::vector<float> heights (side * side);
    for (std::size_t z = 0; z < side; ++z)
      for (std::size_t x = 0; x < side; ++x) {
        const float fx = static_cast<float> (x);
        const float fz = static_cast<float> (z);
        const float depth =
          std::max (strip_depth (std::fabs (fx - 40.0f), fz),
                    strip_depth (std::min (fx, 100.0f - fx), fz));
        heights[z * side + x] = x >= 62 && x <= 78 ? 30.0f : 60.0f - depth;
      }
    return make_elevation_map (TerrainDomain (side,
                                              side,
                                              spacing * mp_units::si::metre,
                                              spacing * mp_units::si::metre),
                               heights);
  }
}

MOPPE_TEST (ground_interpolates_across_both_seams_but_snaps_depth_cells) {
  const TerrainDomain domain (3, 2, 2.f * u::m, 4.f * u::m);
  const std::array heights { elevation (0),  elevation (99), elevation (8),
                             elevation (16), elevation (99), elevation (40) };
  const BilinearGround ground { domain, heights };
  const auto point = plan_position (-0.5f, -3.f);
  // One quarter in the last column, three quarters in the last row.
  MOPPE_CHECK (ground.at (point) == elevation (17));
  MOPPE_CHECK (ground.at (plan_position (5.5f, 5.f)) == elevation (17));
  MOPPE_CHECK (ground.nearest_cell (point) == 3);
}

MOPPE_TEST (inland_bus_loop_can_start_at_the_trailhead) {
  const TerrainDomain domain (32, 32, 20.0f * u::m, 20.0f * u::m);
  auto terrain =
    make_elevation_map (domain, std::vector<float> (domain.size (), 60));
  auto flood = analyze_standing_water (terrain, elevation (50));
  auto roads = plan_roads (domain,
                           elevations (terrain),
                           flood,
                           analyze_drainage (terrain),
                           {},
                           1e6f * u::m * u::m,
                           CellIndex { 100 },
                           elevation (50),
                           7);
  MOPPE_CHECK (std::ranges::none_of (roads.places, [] (const auto& place) {
    return place.kind == RoadPlace::Kind::Landing;
  }));
  MOPPE_CHECK (std::ranges::count (roads.roads, true, &Road::loop) == 1);
}

MOPPE_TEST (roads_reach_the_sea_round_lakes_and_mires_rather_than_through) {
  const ElevationMap terrain = lake_country ();
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  // Two patches of mire straddle the trailhead's way north and south,
  // leaving narrow dry ground either side.
  using Mire =
    mp_units::quantity<moppe::map::sphagnum_abundance[mp_units::one], float>;
  std::vector<Mire> mire (side * side,
                          0.0f * moppe::map::sphagnum_abundance[mp_units::one]);
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 15; x <= 25; ++x)
      if ((z >= 30 && z <= 45) || (z >= 55 && z <= 70))
        mire[z * side + x] =
          1.0f * moppe::map::sphagnum_abundance[mp_units::one];
  const RoadNetwork network =
    plan_roads (terrain.domain (),
                elevations (terrain),
                flood,
                drainage,
                { .mire = mire },
                1.0e9f * mp_units::si::metre * mp_units::si::metre,
                CellIndex { static_cast<std::uint32_t> (50 * side + 20) },
                elevation (sea_level),
                7);

  MOPPE_CHECK (!network.places.empty ());
  MOPPE_CHECK (network.places.front ().kind == RoadPlace::Kind::Trailhead);
  bool landing = false;
  for (const RoadPlace& place : network.places)
    landing = landing || place.kind == RoadPlace::Kind::Landing;
  MOPPE_CHECK (landing);

  // The lakes are six metres deep down their middles; no road may cross
  // more than their shelving edges.
  const float period = side * spacing;
  float deepest = 0.0f;
  float boggiest = 0.0f;
  for (const Road& road : network.roads) {
    if (road.kind != Road::Kind::Road)
      continue;
    for (const plan_position_t& point : road.points) {
      const auto cell = [&] (float m) {
        return static_cast<std::size_t> (
                 std::lround (wrap_coordinate (m, period) / spacing)) %
               side;
      };
      const std::size_t at =
        cell (plan_value (point).z ()) * side + cell (plan_value (point).x ());
      deepest = std::max (deepest, flood.water_depth_m (at));
      boggiest = std::max (boggiest, number (mire[at]));
    }
  }
  MOPPE_CHECK (deepest < 3.0f);
  MOPPE_CHECK (boggiest < 0.5f);

  // One road goes once round the world through the landing and closes on
  // itself there, a period on, and is paved: the bus's.
  const std::vector<bool> paved = paved_roads (network);
  std::size_t loops = 0;
  for (std::size_t r = 0; r < network.roads.size (); ++r) {
    const Road& road = network.roads[r];
    if (!road.loop)
      continue;
    ++loops;
    MOPPE_CHECK (paved[r]);
    const moppe::Vec2 first = plan_value (road.points.front ());
    const moppe::Vec2 last = plan_value (road.points.back ());
    const float laps_x = std::fabs (last.x () - first.x ()) / period;
    const float laps_z = std::fabs (last.z () - first.z ()) / period;
    MOPPE_CHECK ((std::fabs (laps_x - 1.0f) < 1e-3f && laps_z < 1e-3f) ||
                 (std::fabs (laps_z - 1.0f) < 1e-3f && laps_x < 1e-3f));
    bool at_landing = false;
    for (const RoadPlace& place : network.places)
      at_landing =
        at_landing || (place.kind == RoadPlace::Kind::Landing &&
                       hypot (minimum_image (place.at - road.points.front (),
                                             square (period))) < 25.0f * u::m);
    MOPPE_CHECK (at_landing);
    for (const RoadTurning& turning : road_turnings (network, square (period)))
      MOPPE_CHECK (turning.road != r);
  }
  MOPPE_CHECK (loops == 1);

  // Every way carries some journey and is no older than the places it
  // joins; the trailhead is still in use.
  float oldest = 0.0f;
  for (const RoadPlace& place : network.places)
    oldest = std::max (oldest, years (place.founded));
  MOPPE_CHECK (years (network.places.front ().abandoned) == 0.0f);
  for (const Road& road : network.roads) {
    MOPPE_CHECK (road.traffic > 0);
    MOPPE_CHECK (years (road.age) > 0.0f && years (road.age) <= oldest);
  }
}

namespace {
  // A field 60 m above the sea with a ridge across it, 24 m high and
  // 240 m through: a 20% climb each side, more than a road may cut or fill
  // its way over within its allowances.
  ElevationMap ridge_country () {
    std::vector<float> heights (side * side);
    for (std::size_t z = 0; z < side; ++z)
      for (std::size_t x = 0; x < side; ++x) {
        const float from_ridge =
          std::fabs (static_cast<float> (x) * 5.0f - 250.0f);
        heights[z * side + x] =
          60.0f + std::max (0.0f, 24.0f - 0.2f * from_ridge);
      }
    return make_elevation_map (
      TerrainDomain (
        side, side, 5.0f * mp_units::si::metre, 5.0f * mp_units::si::metre),
      heights);
  }
}

MOPPE_TEST (built_roads_hold_their_grade_and_meet_where_they_join) {
  const ElevationMap terrain = ridge_country ();
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  RoadNetwork network;
  // Over the ridge, west to east, and a branch leaving it on the ridge's
  // flank northward.
  Road over { .kind = Road::Kind::Road };
  for (float x = 100.0f; x <= 400.0f; x += 4.0f)
    over.points.push_back (plan_position (x, 250.0f));
  Road branch { .kind = Road::Kind::Road };
  for (float z = 249.0f; z >= 100.0f; z -= 4.0f)
    branch.points.push_back (plan_position (236.0f, z));
  network.roads = { over, branch };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);

  const Road& formed = network.roads[0];
  float steepest = 0.0f;
  for (std::size_t i = 1; i < formed.points.size (); ++i)
    steepest =
      std::max (steepest,
                std::fabs (surface_elevation_value (formed.heights[i]) -
                           surface_elevation_value (formed.heights[i - 1])) /
                  4.0f);
  MOPPE_CHECK (steepest <= number (parameters.maximum_grade) + 1e-3f);
  MOPPE_CHECK (built.steep_points == 0);
  // It cut through the crest rather than climbing it, deeper than the cut
  // allowed, rather than steepening.
  MOPPE_CHECK (
    surface_elevation_value (formed.heights[formed.points.size () / 2]) <
    84.0f - 0.4f - meters_value (parameters.maximum_cut));
  MOPPE_CHECK (built.cut > 0.0 * mp_units::si::metre * mp_units::si::metre *
                             mp_units::si::metre);

  // The branch starts at the height of the road it leaves.
  const std::size_t at = static_cast<std::size_t> ((236.0f - 100.0f) / 4.0f);
  MOPPE_CHECK_NEAR (surface_elevation_value (network.roads[1].heights.front ()),
                    surface_elevation_value (formed.heights[at]),
                    0.05f);

  // The tread's crown is what the formed ground holds on the line, and
  // ground well away from both roads is left as it was.
  const auto height = [&] (std::size_t x, std::size_t z) {
    return surface_elevation_value (built.heights[z * side + x]);
  };
  MOPPE_CHECK_NEAR (
    height (52, 50), surface_elevation_value (formed.heights[40]), 0.05f);
  MOPPE_CHECK (height (50, 90) ==
               surface_elevation_value (elevations (terrain)[90 * side + 50]));
  MOPPE_CHECK (number (built.influence[50 * side + 70]) > 0.99f);
  MOPPE_CHECK (number (built.influence[80 * side + 70]) == 0.0f);
}

// The big pass requires a local exception. It must not relax the grade
// at the little ridge a kilometre away. Unequal spacing is deliberate,
// as on roads sampled more often in the bends.
MOPPE_TEST (a_mountain_pass_does_not_set_the_grade_for_the_whole_road) {
  const TerrainDomain domain (side, side, spacing * u::m, spacing * u::m);
  ElevationMap terrain (domain);
  auto& ground = spatial::get<surface_elevation> (terrain);
  for (std::size_t z = 0; z < side; ++z) {
    for (std::size_t x = 0; x < side; ++x) {
      const auto at = static_cast<float> (x) * spacing;
      const auto local = std::max (0.f, 24.f - 0.20f * std::abs (at - 360.f));
      const auto distant =
        std::max (0.f, 60.f - 0.30f * std::abs (at - 1460.f));
      // Leave both ends of each ridge open to drainage.
      const float fall =
        0.1f * std::abs (static_cast<float> (z) * spacing - 1000.f);
      ground[z * side + x] =
        elevation (80.f + std::max (0.0f, local + distant - fall));
    }
  }
  const FloodField flood { .surface = FloodSurface (domain) };
  const DrainageGraph drainage { .readings = DrainageReadings (domain) };
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  for (int x = 40; x <= 1910; x += x % 20 == 0 ? 6 : 14)
    road.points.push_back (plan_position (static_cast<float> (x), 1000.f));
  network.roads.push_back (road);
  const RoadFormation parameters;
  const auto built = form_roads (
    domain, elevations (terrain), network, flood, drainage, parameters);
  MOPPE_CHECK (built.steep_points > 0);
  const auto& route = network.roads.front ();
  auto steepest = 0.f * grade[mp_units::one];
  for (std::size_t i = 1; i < route.points.size (); ++i) {
    const auto run = hypot (route.points[i] - route.points[i - 1]);
    const meters_t rise = quantity_cast<mp_units::isq::length> (
      abs (route.heights[i] - route.heights[i - 1]));
    const auto slope = quantity_cast<grade> (rise / run);
    if (plan_value (route.points[i]).x () < 900.f)
      steepest = std::max (steepest, slope);
    MOPPE_CHECK (number (slope) <= 0.281f);
  }
  MOPPE_CHECK (number (steepest) > 0.08f);
  MOPPE_CHECK (number (steepest) <= number (parameters.maximum_grade) + 1e-3f);
}

// The exact road surface is the crowned tread over a built road, the
// field past its blend, and it is the same road across the torus's seam.
MOPPE_TEST (road_surface_is_the_crowned_tread_and_the_field_beyond) {
  RoadNetwork network;
  // A road climbing east at 5% across the seam at x = 1000, and a footpath.
  Road road { .kind = Road::Kind::Road };
  for (float x = 960.0f; x <= 1040.0f; x += 4.0f) {
    road.points.push_back (plan_position (x, 300.0f));
    road.heights.push_back (elevation (100.0f + 0.05f * (x - 960.0f)));
  }
  Road path { .kind = Road::Kind::Footpath };
  for (float z = 500.0f; z <= 560.0f; z += 4.0f) {
    path.points.push_back (plan_position (200.0f, z));
    path.heights.push_back (elevation (80.0f));
  }
  network.roads = { road, path };
  const RoadFormation formation;
  const RoadSurface surface (network, square (1000.0f), formation);
  constexpr float field = 70.0f;

  // On the line, past the seam: x = 1010 is x = 10. A gravel road's crown
  // of loose stone lies on the formed tread.
  const float top = 102.5f + meters_value (RoadSurface::gravel);
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (10.0f, 300.0f), elevation (field)),
    top,
    1e-3f);
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (1010.0f, 300.0f), elevation (field)),
    top,
    1e-3f);
  // Crowned: two metres off the line it lies a crown's slope lower, the
  // same on either side.
  const float off = top - 2.0f * number (formation.crown);
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (10.0f, 302.0f), elevation (field)),
    off,
    1e-3f);
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (10.0f, 298.0f), elevation (field)),
    off,
    1e-3f);
  // Past the shoulder and the blend it is the field again.
  const float beyond = meters_value (formation.half_width + formation.shoulder +
                                     RoadSurface::blend) +
                       0.1f;
  MOPPE_CHECK (ground_at (surface, 10.0f, 300.0f + beyond, field) == field);
  // The sample says where along and which way.
  const RoadSample at = surface.nearest (plan_position (990.0f, 301.0f));
  MOPPE_CHECK (at.found && at.kind == Road::Kind::Road);
  MOPPE_CHECK_NEAR (meters_value (at.along), 30.0f, 1e-3f);
  MOPPE_CHECK_NEAR (std::fabs (meters_value (at.across)), 1.0f, 1e-3f);
  MOPPE_CHECK_NEAR (number (at.grade), 0.05f, 1e-4f);
  // A footpath is found but leaves the ground alone.
  MOPPE_CHECK (surface.nearest (plan_position (200.5f, 530.0f)).kind ==
               Road::Kind::Footpath);
  MOPPE_CHECK (ground_at (surface, 200.5f, 530.0f, field) == field);
}

namespace {
  // A field 60 m above the sea, falling gently south, cut by a valley
  // 4 m deep down its middle whose sides climb at one in five.
  // `knoll` metres of a hummock rise on the valley floor beside the river.
  ElevationMap valley_country (float knoll = 0.0f) {
    std::vector<float> heights (side * side);
    for (std::size_t z = 0; z < side; ++z)
      for (std::size_t x = 0; x < side; ++x) {
        const float from_floor =
          std::fabs (static_cast<float> (x) * 5.0f - 250.0f);
        heights[z * side + x] = 60.0f - 0.01f * static_cast<float> (z) * 5.0f -
                                std::max (0.0f, 4.0f - 0.2f * from_floor);
      }
    heights[49 * side + 49] += knoll;
    heights[51 * side + 49] += knoll;
    return make_elevation_map (
      TerrainDomain (
        side, side, 5.0f * mp_units::si::metre, 5.0f * mp_units::si::metre),
      heights);
  }
}

MOPPE_TEST (a_trail_rounds_the_hillside_before_cutting_its_bench) {
  const TerrainDomain domain (128, 128, 2.f * u::m, 2.f * u::m);
  const std::vector<SurfaceElevation> ground (domain.size (), elevation (80));
  const DrainageGraph drainage { .readings = DrainageReadings (domain) };
  FloodField flood { .surface = FloodSurface (domain) };
  const auto nose = plan_position (256.f, 100.f);
  const auto start = plan_position (223.f, 100.f);
  const auto end = plan_position (256.f, 137.f);
  const auto bend = [&] (WayTier tier, bool fork) {
    RoadNetwork network;
    network.roads.push_back ({ .kind = Road::Kind::Footpath,
                               .points = { start, nose, end },
                               .tier = tier });
    if (fork)
      network.roads.push_back (
        { .kind = Road::Kind::Footpath,
          .points = { plan_position (0, 100), plan_position (35, 100) },
          .tier = WayTier::FaintPath });
    (void)form_roads (domain, ground, network, flood, drainage);
    return network.roads.front ();
  };
  for (const auto tier : { WayTier::Trail, WayTier::FaintPath }) {
    const auto trail = bend (tier, false);
    const auto& p = trail.points;
    MOPPE_CHECK (p.front () == start && p.back () == end);
    MOPPE_CHECK (p.size () == trail.heights.size () &&
                 p.size () == trail.outslope.size ());
    for (std::size_t i = 1; i + 1 < p.size (); ++i) {
      // The square corner has become a rideable arc with a tangent
      // at each end. No chattering extra stations or shortcuts.
      MOPPE_CHECK (length (p[i] - nose) > 2.f * u::m);
      MOPPE_CHECK (length (p[i] - p[i - 1]) > .2f * u::m);
      const auto a = direction_of (p[i] - p[i - 1]);
      const auto b = direction_of (p[i + 1] - p[i]);
      MOPPE_CHECK (dot (plan_value (a), plan_value (b)) > .96f);
    }
    // A branch arriving on the other side of the seam fixes the fork.
    const auto pinned = bend (tier, true);
    MOPPE_CHECK (std::ranges::contains (pinned.points, nose));
  }
  // An oxbow in the inside corner leaves both old legs dry.
  auto& pond = spatial::get<standing_water_depth> (flood.surface);
  for (int z = 51; z <= 55; ++z)
    for (int x = 123; x <= 127; ++x)
      pond[z * 128 + x] = .4f * standing_water_depth[u::m];
  const auto dry = bend (WayTier::Trail, false);
  const BilinearGround bed { domain, ground };
  for (const auto p : dry.points)
    MOPPE_CHECK (flood.water_depth_m (bed.nearest_cell (p)) == 0.f);
}

MOPPE_TEST (a_trail_benches_the_valley_side_and_sheds_water_downhill) {
  const auto land = valley_country ();
  RoadNetwork net;
  net.roads.push_back (
    { .kind = Road::Kind::Footpath,
      .points = { plan_position (240, 170), plan_position (240, 230) },
      .tier = WayTier::Trail });
  (void)form_roads (land.domain (),
                    elevations (land),
                    net,
                    analyze_standing_water (land, elevation (50)),
                    analyze_drainage (land));
  RoadSurface surface (net, square (500));
  // At z=200 the centre stands at 56 m. Across the tread the hillside
  // falls 20 cm per metre to the east; the bench falls just five.
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (239.5f, 200), elevation (56.1f)),
    56.025f,
    .001f);
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (240.5f, 200), elevation (55.9f)),
    55.975f,
    .001f);
  MOPPE_CHECK_NEAR (
    formed_at (surface, plan_position (244, 200), elevation (55.2f)),
    55.2f,
    .001f);
}

// On a 20 m heightfield the old five-cell stencil bought a bridge
// over a river two cells away. The real crossing is between two road
// samples AND between two drainage cells, across the map seam.
MOPPE_TEST (road_bridges_the_stream_it_crosses_not_a_distant_bank) {
  const TerrainDomain domain (side, side, spacing * u::m, spacing * u::m);
  const std::vector<SurfaceElevation> ground (domain.size (), elevation (80));
  const FloodField flood { .surface = FloodSurface (domain) };
  DrainageGraph drainage { .readings = DrainageReadings (domain),
                           .receiver =
                             std::vector<CellIndex> (domain.size (), no_cell) };
  const auto stream = (side - 1) * side + 50;
  drainage.receiver[stream] = CellIndex { 50 };
  spatial::get<contributing_area> (drainage.readings)[stream] =
    250000.f * contributing_area[u::m2];

  const auto across = [&] (meters_t z) {
    RoadNetwork network;
    Road road { .kind = Road::Kind::Road };
    for (int x = 795; x < 1210; x += 10)
      road.points.push_back (plan_position (static_cast<float> (x) * u::m, z));
    network.roads.push_back (road);
    const auto result =
      form_roads (domain, ground, network, flood, drainage, {});
    MOPPE_CHECK (result.bridges == network.roads.front ().bridges.size ());
    return network.roads.front ();
  };
  const Road near = across (-10.0f * u::m);
  MOPPE_CHECK (near.bridges.size () == 1);
  const auto span = near.bridges.front ();
  MOPPE_CHECK (x_of (near.points[span.first]) < 1000.f * u::m);
  MOPPE_CHECK (x_of (near.points[span.last]) > 1000.f * u::m);
  const Road bank = across (30.f * u::m);
  MOPPE_CHECK (bank.bridges.empty () && bank.culverts.empty ());
}

// A road across a river's valley bridges it: the deck stands clear of
// the water on abutments at its banks, the ground beneath is left to the
// river, and every body on the road drives over the deck.
MOPPE_TEST (roads_bridge_the_rivers_they_cross) {
  const ElevationMap terrain = valley_country ();
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  const std::size_t floor = 50 * side + 50;
  const float river =
    drainage.contributing_area_at (CellIndex { floor })
      .numerical_value_in (mp_units::si::metre * mp_units::si::metre);
  MOPPE_CHECK (river > 2000.0f);
  RoadNetwork network;
  Road over { .kind = Road::Kind::Road };
  for (float x = 100.0f; x <= 400.0f; x += 4.0f)
    over.points.push_back (plan_position (x, 250.0f));
  network.roads = { over };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area =
    0.5f * river * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);

  const Road& formed = network.roads[0];
  MOPPE_CHECK (built.bridges == 1);
  MOPPE_CHECK (formed.bridges.size () == 1);
  const RoadBridge& bridge = formed.bridges.front ();
  const float from = plan_value (formed.points[bridge.first]).x ();
  const float to = plan_value (formed.points[bridge.last]).x ();
  // Over the river, not the whole valley's walk across.
  MOPPE_CHECK (from < 250.0f && to > 250.0f);
  MOPPE_CHECK (to - from < meters_value (parameters.longest_bridge));
  // Clear of the water over the valley floor, which is left as it was.
  const float bed = surface_elevation_value (elevations (terrain)[floor]);
  const std::size_t middle = (bridge.first + bridge.last) / 2;
  MOPPE_CHECK (surface_elevation_value (formed.heights[middle]) >
               bed + meters_value (parameters.clearance));
  MOPPE_CHECK (surface_elevation_value (built.heights[floor]) == bed);
  // Driven on, the deck: level across to its kerbs, the river below
  // past them.
  const RoadSurface surface (network, square (500.0f), parameters);
  const RoadSample at = surface.nearest (plan_position (250.0f, 251.0f));
  MOPPE_CHECK (at.found && at.bridge);
  MOPPE_CHECK_NEAR (ground_at (surface, 250.0f, 251.0f, bed),
                    surface_elevation_value (formed.heights[middle]),
                    0.2f);
  MOPPE_CHECK (
    ground_at (surface,
               250.0f,
               250.0f + meters_value (at.half_width + at.shoulder) + 0.5f,
               bed) == bed);
  // Off the bridge the road is the crowned tread again.
  MOPPE_CHECK (!surface.nearest (plan_position (130.0f, 250.0f)).bridge);
}

MOPPE_TEST (
  paved_surface_has_a_wearing_course_a_stone_shoulder_and_flush_deck) {
  Road road { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  for (int x = 20; x <= 80; x += 4) {
    road.points.push_back (plan_position (x * u::m, 50.0f * u::m));
    road.heights.push_back (elevation (10.0f));
  }
  road.bridges.push_back ({ .first = 6, .last = 9 });
  RoadNetwork network;
  network.roads.push_back (std::move (road));
  const RoadSurface surface (network, square (100.0f));
  const auto lane = surface.nearest (plan_position (32.0f, 50.0f));
  MOPPE_CHECK (lane.paved);
  const auto edge = lane.half_width;
  const auto shoulder = lane.shoulder;
  const auto formation =
    elevation (10.0f) - edge * number (surface.formation ().crown);
  const auto sample = [&] (meters_t along, meters_t across) {
    return surface.ground (plan_position (along, 50.0f * u::m + across),
                           elevation (8.0f));
  };
  constexpr auto station = 32.0f * u::m;
  constexpr auto mm = 0.001f * u::m;
  const auto stone_edge = sample (station, edge + 0.055f * u::m);
  MOPPE_CHECK (abs (sample (station, 0.0f * u::m) - elevation (10.145f)) < mm);
  MOPPE_CHECK (stone_edge > formation + .100f * u::m);
  MOPPE_CHECK (stone_edge < formation + .140f * u::m);
  MOPPE_CHECK (stone_edge > sample (station, edge + shoulder / 2));
  MOPPE_CHECK (abs (sample (station, edge + shoulder) - formation) < mm);
  // A grader rolls a fillet back against the asphalt. The shoulder
  // carries the original volume of crushed stone at every station.
  // The average of each cubic fall is exactly half its height.
  for (const auto width : { .24f * u::m, shoulder, 1.65f * u::m }) {
    const auto stone =
      RoadSurface::pavement_base * (edge + (width + .050f * u::m) / 2);
    const auto course = RoadSurface::asphalt * edge;
    for (const auto on : { 0.f, 3.75f, 60.f, 25110.7f })
      for (const auto sign : { -1.f, 1.f }) {
        auto check = lane;
        check.along = on * u::m;
        check.shoulder = width;
        constexpr int slices = 768;
        const auto dx = (edge + width) / float (slices);
        auto sum = meters_t {};
        auto prev = RoadSurface::pavement_base + RoadSurface::asphalt;
        for (int i = 0; i < slices; ++i) {
          const auto d = (float (i) + .5f) * dx;
          check.across = sign * d;
          const auto base =
            check.centre -
            std::min (edge, d) * number (surface.formation ().crown);
          const meters_t rise (surface.section (check, elevation (8.f)) - base);
          MOPPE_CHECK (rise >= -mm);
          if (d >= edge - .055f * u::m)
            MOPPE_CHECK (rise <= prev + .01f * mm);
          else
            MOPPE_CHECK (rise <= RoadSurface::pavement_base +
                                   RoadSurface::asphalt + 4.f * mm);
          sum += rise;
          prev = rise;
        }
        MOPPE_CHECK (abs (sum * dx - stone - course) < .02f * mm * u::m);
      }
  }
  for (const auto end : { 44.0f * u::m, 56.0f * u::m })
    for (const auto y : { 0.f * u::m,
                          1.8f * u::m,
                          -1.8f * u::m,
                          1.3f * u::m,
                          -2.9f * u::m,
                          edge - mm })
      MOPPE_CHECK (abs (sample (end - 0.01f * u::m, y) -
                        sample (end + 0.01f * u::m, y)) < mm);
}

// Both tyres wander together. Only the wider lanes carry two lines
// of traffic. Check volume within each wheel path independently, with
// the camber removed. There is no excavation across the centre line.
MOPPE_TEST (paved_wheel_paths_push_stone_aside_without_losing_it) {
  const RoadSurface surface (RoadNetwork {}, square (100.f));
  RoadSample lane {};
  lane.found = true;
  lane.paved = true;
  lane.kind = Road::Kind::Road;
  lane.centre = elevation (1.f);
  lane.shoulder = .45f * u::m;
  constexpr auto mm = .001f * u::m;
  const auto flow = [&] (meters_t at) {
    lane.across = at;
    const auto unworn = lane.centre + RoadSurface::pavement_base +
                        RoadSurface::asphalt -
                        abs (at) * number (surface.formation ().crown);
    return meters_t (surface.section (lane, elevation (0.f)) - unworn);
  };
  for (const auto half : { 1.32f, 2.8f, 2.85f, 4.f }) {
    lane.half_width = half * u::m;
    const auto offset = paved_lane_offset (lane.half_width);
    MOPPE_CHECK ((offset > meters_t {}) == (half >= 2.85f));
    for (const auto on : { 0.f, 9.5f, 24.7f, 22161.8f }) {
      lane.along = on * u::m;
      const auto drift =
        (.083f * cr::sin (.131f * on) + .055f * cr::sin (1.37f + .236f * on)) *
        u::m;
      MOPPE_CHECK (abs (flow ({})) < .01f * mm);
      MOPPE_CHECK (abs (flow (offset)) < .01f * mm);
      for (const auto sign : { -1.f, 1.f })
        for (const auto wheel : { -1.f, 1.f }) {
          if (offset == meters_t {} && sign < 0.f)
            continue;
          const auto centre = sign * (offset + drift + wheel * .76f * u::m);
          const auto depth = -flow (centre);
          MOPPE_CHECK (depth > .79f * mm && depth < 7.61f * mm);
          MOPPE_CHECK (flow (centre - 145 * mm) > depth * .55f);
          MOPPE_CHECK (flow (centre + 145 * mm) > depth * .55f);
          auto sum = meters_t {};
          for (int i = -150; i < 150; ++i)
            sum += flow (centre + (float (i) + .5f) * 2.f * mm);
          MOPPE_CHECK (abs (sum * 2.f * mm) < .2f * mm * mm);
        }
    }
  }
  lane.half_width = 1.f * u::m;
  MOPPE_CHECK (abs (flow (.76f * u::m)) < .01f * mm);
}

// A knoll of the floodplain under a bridge's span stands no higher than
// the deck's underside: it is cut away rather than poking up through the
// planks, where the deck's riders would meet it.
MOPPE_TEST (a_bridge_span_is_cut_clear_of_the_ground_beneath) {
  const ElevationMap terrain = valley_country (6.0f);
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  const float river =
    drainage.contributing_area_at (CellIndex { 50 * side + 50 })
      .numerical_value_in (mp_units::si::metre * mp_units::si::metre);
  RoadNetwork network;
  Road over { .kind = Road::Kind::Road };
  for (float x = 100.0f; x <= 400.0f; x += 4.0f)
    over.points.push_back (plan_position (x, 250.0f));
  network.roads = { over };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area =
    0.5f * river * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);
  const Road& formed = network.roads[0];
  MOPPE_CHECK (formed.bridges.size () == 1);
  // The knoll stood above the deck, beside its line.
  const std::size_t knoll = 51 * side + 49;
  const RoadSurface surface (network, square (500.0f), parameters);
  const RoadSample over_knoll =
    surface.nearest (plan_position (245.0f, 255.0f));
  MOPPE_CHECK (over_knoll.bridge);
  MOPPE_CHECK (surface_elevation_value (elevations (terrain)[knoll]) >
               surface_elevation_value (over_knoll.centre));
  MOPPE_CHECK (surface_elevation_value (built.heights[knoll]) <=
               surface_elevation_value (over_knoll.centre) -
                 meters_value (parameters.deck_depth) + 1e-3f);
  // Out past the tread and a lattice step, the floodplain is its own.
  const std::size_t aside = 53 * side + 49;
  MOPPE_CHECK (surface_elevation_value (built.heights[aside]) ==
               surface_elevation_value (elevations (terrain)[aside]));
}

// A road across a small stream crosses it on an embankment over a
// culvert: the tread stands clear of the water, and along the pipe's line
// the ground is left for the water to pass under.
MOPPE_TEST (roads_cross_small_streams_on_embankments_over_culverts) {
  const ElevationMap terrain = valley_country ();
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  const std::size_t floor = 50 * side + 50;
  const float stream =
    drainage.contributing_area_at (CellIndex { floor })
      .numerical_value_in (mp_units::si::metre * mp_units::si::metre);
  RoadNetwork network;
  Road over { .kind = Road::Kind::Road };
  for (float x = 100.0f; x <= 400.0f; x += 4.0f)
    over.points.push_back (plan_position (x, 250.0f));
  network.roads = { over };
  RoadFormation parameters;
  parameters.culvert_area =
    0.5f * stream * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);

  const Road& formed = network.roads[0];
  MOPPE_CHECK (formed.bridges.empty ());
  MOPPE_CHECK (formed.culverts.size () == 1);
  const RoadCulvert& culvert = formed.culverts.front ();
  MOPPE_CHECK_NEAR (plan_value (formed.points[culvert.at]).x (), 250.0f, 6.0f);
  const float bed = surface_elevation_value (elevations (terrain)[floor]);
  // Over the pipe and a freeboard, not down at the bed.
  MOPPE_CHECK (surface_elevation_value (formed.heights[culvert.at]) >=
               bed + meters_value (culvert.diameter) +
                 meters_value (parameters.freeboard) - 0.05f);
  MOPPE_CHECK (built.steep_points == 0);
  // The pipe's line is left to the water; beside it the embankment
  // stands under the tread.
  MOPPE_CHECK (surface_elevation_value (built.heights[floor]) == bed);
  const std::size_t beside =
    50 * side + static_cast<std::size_t> (std::lround (
                  (plan_value (formed.points[culvert.at]).x () + 7.0f) / 5.0f));
  MOPPE_CHECK (surface_elevation_value (built.heights[beside]) >
               surface_elevation_value (elevations (terrain)[beside]) + 0.3f);
}

// Round a bend on a grade the tread is one surface: both segments give a
// point on the mitre between them the same height, where measuring along
// each segment square to it would leave a step on the inside of the bend.
MOPPE_TEST (road_surface_keeps_its_height_round_a_bend) {
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  // East at 10% up to (500, 500), then on at thirty degrees to it.
  float height = 100.0f;
  for (float x = 440.0f; x <= 500.0f; x += 4.0f) {
    road.points.push_back (plan_position (x, 500.0f));
    road.heights.push_back (elevation (height));
    height += 0.4f;
  }
  for (int k = 1; k <= 15; ++k) {
    road.points.push_back (
      plan_position (500.0f + 4.0f * k * 0.8660254f, 500.0f + 4.0f * k * 0.5f));
    road.heights.push_back (elevation (height));
    height += 0.4f;
  }
  network.roads = { road };
  const RoadSurface surface (network, square (1000.0f));
  // Round the bend's corner two metres out, a degree at a time: on the
  // inside across the mitre, on the outside round the corner.
  float steepest = 0.0f;
  float last =
    formed_at (surface, plan_position (502.0f, 500.0f), elevation (0.0f));
  for (int degree = 1; degree <= 360; ++degree) {
    const float angle = static_cast<float> (degree) * 0.01745329f;
    const float here =
      formed_at (surface,
                 plan_position (500.0f + 2.0f * std::cos (angle),
                                500.0f + 2.0f * std::sin (angle)),
                 elevation (0.0f));
    steepest = std::max (steepest, std::fabs (here - last));
    last = here;
  }
  // A degree is 3.5 cm of the way round: the grade and the crown make
  // half a centimetre of that at most.
  MOPPE_CHECK (steepest < 0.01f);
}

// A cart road that joins no other ends in a turning place lying back
// along it, level with its end, and is no road past it.
MOPPE_TEST (roads_end_in_turning_places_and_no_further_on) {
  const ElevationMap terrain = ridge_country ();
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  RoadNetwork network;
  Road over { .kind = Road::Kind::Road };
  for (float x = 100.0f; x <= 400.0f; x += 4.0f)
    over.points.push_back (plan_position (x, 250.0f));
  Road branch { .kind = Road::Kind::Road };
  for (float z = 249.0f; z >= 100.0f; z -= 4.0f)
    branch.points.push_back (plan_position (236.0f, z));
  network.roads = { over, branch };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);

  // Both ends of the road over the ridge, and the branch's far end; not
  // where the branch leaves the road.
  const std::vector<RoadTurning> turnings =
    road_turnings (network, square (500.0f));
  MOPPE_CHECK (turnings.size () == 3);
  MOPPE_CHECK (turnings[0].road == 0 && !turnings[0].back);
  MOPPE_CHECK (turnings[1].road == 0 && turnings[1].back);
  MOPPE_CHECK (turnings[2].road == 1 && turnings[2].back);
  // The pad's length of road before each is level, and so is the pad.
  const Road& formed = network.roads[0];
  MOPPE_CHECK (formed.heights[0] == formed.heights[1] &&
               formed.heights[1] == formed.heights[2]);
  for (const SurfaceElevation pad : turnings[0].heights)
    MOPPE_CHECK_NEAR (surface_elevation_value (pad),
                      surface_elevation_value (formed.heights[0]),
                      1e-4f);
  // The ring passes through the end and nowhere beyond it.
  MOPPE_CHECK_NEAR (
    plan_value (turnings[0].points.front ()).x (), 100.0f, 1e-3f);
  for (const plan_position_t& point : turnings[0].points)
    MOPPE_CHECK (plan_value (point).x () >= 100.0f - 1e-3f);
  // The ground is formed for the pad: trodden five metres to the side of
  // the end, where the road alone leaves the ground all but untouched.
  MOPPE_CHECK (number (built.influence[51 * side + 20]) > 0.9f);

  const RoadSurface surface (network, square (500.0f), parameters);
  constexpr float field = 10.0f;
  // On the pad, four metres to the side of its middle, the tread.
  MOPPE_CHECK_NEAR (ground_at (surface, 102.0f, 254.0f, field),
                    surface_elevation_value (formed.heights[0]),
                    0.1f);
  // Six metres past the end, on the road's own line, the field: the
  // tread ends rounded at the end and does not run on.
  MOPPE_CHECK (ground_at (surface, 94.0f, 250.0f, field) == field);
  MOPPE_CHECK (!surface.nearest (plan_position (89.0f, 250.0f)).found ||
               std::fabs (meters_value (
                 surface.nearest (plan_position (89.0f, 250.0f)).across)) >
                 9.0f);
}

namespace {
  // Level country with one pond in it, a pit twenty metres wide, and the
  // sea far off for it to stand above.
  ElevationMap pond_country () {
    constexpr std::size_t side = 100;
    std::vector<float> heights (side * side, 60.0f);
    for (std::size_t z = 44; z <= 56; ++z)
      for (std::size_t x = 40; x <= 44; ++x)
        heights[z * side + x] = 55.0f;
    for (std::size_t z = 0; z < side; ++z)
      for (std::size_t x = 80; x <= 90; ++x)
        heights[z * side + x] = 30.0f;
    return make_elevation_map (
      TerrainDomain (
        side, side, 5.0f * mp_units::si::metre, 5.0f * mp_units::si::metre),
      heights);
  }
}

// A road planned out into water stops on the bank, and stands a
// freeboard over the water beside it.
MOPPE_TEST (a_road_into_water_ends_on_the_bank_above_it) {
  const ElevationMap terrain = pond_country ();
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  MOPPE_CHECK (flood.water_depth_m (50 * 100 + 42) > 4.0f);
  const DrainageGraph drainage = analyze_drainage (terrain);
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  for (float x = 100.0f; x <= 212.0f; x += 4.0f)
    road.points.push_back (plan_position (x, 250.0f));
  network.roads = { road };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);
  const Road& formed = network.roads[0];
  // The pond's first cell is at x = 200; the last dry point is at 196.
  MOPPE_CHECK_NEAR (plan_value (formed.points.back ()).x (), 196.0f, 1e-3f);
  MOPPE_CHECK (formed.heights.size () == formed.points.size ());
  MOPPE_CHECK (surface_elevation_value (formed.heights.back ()) >=
               60.0f + meters_value (parameters.freeboard) - 1e-3f);
  // Away from the water it runs on the ground.
  MOPPE_CHECK_NEAR (surface_elevation_value (formed.heights[5]), 60.0f, 0.05f);
  MOPPE_CHECK (built.steep_points == 0);
}

// A road cut into a sloping hillside carves an uphill roadside ditch
// lower than its shoulder so hillside runoff stays off the tread.
MOPPE_TEST (a_road_cut_into_a_hillside_carves_a_roadside_ditch) {
  constexpr std::size_t side = 100;
  std::vector<float> heights (side * side, 0.0f);
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 0; x < side; ++x)
      heights[z * side + x] =
        50.0f + 0.04f * (200.0f - 2.0f * x) + 0.25f * (2.0f * z);
  const ElevationMap terrain = make_elevation_map (
    TerrainDomain (
      side, side, 2.0f * mp_units::si::metre, 2.0f * mp_units::si::metre),
    heights);
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (0.0f * mp_units::si::metre));
  const DrainageGraph drainage = analyze_drainage (terrain);
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  for (meters_t x = 20.0f * u::m; x <= 180.0f * u::m; x += 4.0f * u::m)
    road.points.push_back (plan_position (x, 100.0f * u::m));
  network.roads = { road };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);
  // Mid-road at x = 100 (col 50), centerline at z = 100 (row 50).
  // The uphill cut side is +z; the ditch floor lies ~5 m north of the
  // centerline (row 52..53, z = 104..106), lower than the tread's edge.
  const SurfaceElevation centre = built.heights[50 * side + 50];
  const SurfaceElevation ditch =
    std::min (built.heights[52 * side + 50], built.heights[53 * side + 50]);
  MOPPE_CHECK (centre - ditch > 0.35f * mp_units::si::metre);
}

// A road crossing a shallow drainage swale whose embankment or cut would
// dam runoff into a closed depression must lift above the ponded level
// instead of leaving the carriageway submerged.
MOPPE_TEST (a_formed_road_does_not_submerge_itself_in_a_dammed_swale) {
  constexpr std::size_t side = 100;
  constexpr moppe::meters_t step = 4.0f * u::m;
  std::vector<float> heights (side * side, 0.0f);
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 0; x < side; ++x) {
      const moppe::meters_t fx = static_cast<float> (x) * step;
      const moppe::meters_t fz = static_cast<float> (z) * step;
      const moppe::meters_t dx = fx - 200.0f * u::m;
      const moppe::meters_t r_west = fx - 130.0f * u::m;
      const moppe::meters_t r_east = fx - 270.0f * u::m;
      const moppe::meters_t swale =
        3.0f * u::m *
        std::exp (-(meters_value (dx) * meters_value (dx)) / 400.0f);
      const moppe::meters_t north_slope =
        0.015f * std::max (0.0f * u::m, 220.0f * u::m - fz);
      const moppe::meters_t south_basin =
        fz > 320.0f * u::m ? -10.0f * u::m : 0.0f * u::m;
      const moppe::meters_t ridges =
        5.0f * u::m *
          std::exp (-(meters_value (r_west) * meters_value (r_west)) / 900.0f) +
        5.0f * u::m *
          std::exp (-(meters_value (r_east) * meters_value (r_east)) / 900.0f);
      heights[z * side + x] = meters_value (60.0f * u::m + north_slope +
                                            ridges - swale + south_basin);
    }
  const ElevationMap terrain =
    make_elevation_map (TerrainDomain (side, side, step, step), heights);
  const FloodField flood = analyze_standing_water (
    terrain, surface_elevation_point (sea_level * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  for (moppe::meters_t x = 40.0f * u::m; x <= 360.0f * u::m; x += step)
    road.points.push_back (plan_position (x, 200.0f * u::m));
  network.roads = { road };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);
  const FloodField after = moppe::terrain::detail::analyze_standing_water (
    terrain.domain (),
    built.heights,
    surface_elevation_point (sea_level * u::m));
  const Road& formed = network.roads[0];
  for (std::size_t i = 0; i < formed.points.size (); ++i) {
    const std::size_t cx =
      static_cast<std::size_t> (std::lround (
        (moppe::x_of (formed.points[i]) / step).numerical_value_in (one))) %
      side;
    const std::size_t cz =
      static_cast<std::size_t> (std::lround (
        (moppe::z_of (formed.points[i]) / step).numerical_value_in (one))) %
      side;
    const std::size_t cell = cz * side + cx;
    const moppe::meters_t sub = quantity_cast<mp_units::isq::length> (
      after.water_level (cell) - formed.heights[i]);
    MOPPE_CHECK (after.water_depth (cell) <= 0.05f * u::m ||
                 sub <= 0.05f * u::m);
  }
}

// Painted river water deeper than a cart road's unbridged tread gets
// spanned by a bridge deck clear of the water, with smooth approaches.
MOPPE_TEST (bridge_wet_roads_spans_flooded_river_stretches) {
  constexpr std::size_t side = 64;
  constexpr moppe::meters_t step = 4.0f * u::m;
  const TerrainDomain domain (side, side, step, step);
  std::vector<SurfaceElevation> ground (domain.size (), elevation (50.0f));
  std::vector<SurfaceElevation> water = ground;
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 28; x <= 34; ++x) {
      ground[z * side + x] = elevation (48.0f);
      water[z * side + x] = elevation (51.0f);
    }
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  for (moppe::meters_t x = 20.0f * u::m; x <= 220.0f * u::m; x += step) {
    road.points.push_back (plan_position (x, 128.0f * u::m));
    road.heights.push_back (elevation (50.0f));
  }
  network.roads = { road };
  const std::size_t added = bridge_wet_roads (domain, ground, water, network);
  MOPPE_CHECK (added == 1);
  const Road& bridged = network.roads[0];
  MOPPE_CHECK (bridged.bridges.size () == 1);
  for (std::size_t i = 0; i < bridged.points.size (); ++i) {
    const std::size_t cx =
      static_cast<std::size_t> (std::lround (
        (moppe::x_of (bridged.points[i]) / step).numerical_value_in (one))) %
      side;
    const std::size_t cz =
      static_cast<std::size_t> (std::lround (
        (moppe::z_of (bridged.points[i]) / step).numerical_value_in (one))) %
      side;
    const std::size_t cell = cz * side + cx;
    if (water[cell] - ground[cell] > 0.05f * u::m)
      MOPPE_CHECK (bridged.heights[i] > water[cell] + 0.5f * u::m);
  }
}

namespace {
  // Read the same endpoint grades as lit-grade in terrain.lisp.
  std::uint32_t lighting_grades (const RoadSurface& surface, std::size_t edge) {
    return surface.index ()[2 * surface.buckets_x () * surface.buckets_z () +
                            RoadSurface::words_per_segment * edge + 1];
  }
}

MOPPE_TEST (journeys_leave_wear_after_the_last_keeper_is_gone) {
  constexpr auto year = age[astronomy::Julian_year];
  RoadNetwork network;
  const auto way =
    [&] (float z, WayTier tier, unsigned traffic, age_t disused = {}) {
      const bool path = tier == WayTier::Trail || tier == WayTier::FaintPath;
      Road road { .kind = path ? Road::Kind::Footpath : Road::Kind::Road,
                  .points = { plan_position (100.f, z),
                              plan_position (160.f, z) },
                  .heights = { elevation (20.f), elevation (20.f) },
                  .traffic = traffic,
                  .age = 150.f * year + disused,
                  .abandoned = disused,
                  .tier = tier };
      if (path)
        road.outslope.resize (2);
      network.roads.push_back (std::move (road));
    };
  way (40, WayTier::Trail, 5);
  way (80, WayTier::Trail, 5, 120.f * year);
  way (120, WayTier::FaintPath, 2);
  way (160, WayTier::ForestTrack, 32);
  way (200, WayTier::CountryRoad, 256);
  RoadSurface surface (network, square (512));
  const auto use = [&] (float z) {
    const auto sample = surface.nearest (plan_position (130.f, z));
    MOPPE_CHECK (sample.found);
    const auto value = surface.tread_use (sample);
    // Shader layout. An outsloped path already uses all of word two.
    const auto offset = 2 * surface.buckets_x () * surface.buckets_z () +
                        RoadSurface::words_per_segment * sample.segment;
    const auto word = surface.index ()[offset + 3];
    MOPPE_CHECK ((word >> 16) == std::uint32_t (value.print));
    MOPPE_CHECK ((word >> 16) <= 2u);
    MOPPE_CHECK (number (value.wear) == float (word & 255) / 255.f);
    MOPPE_CHECK (number (value.upkeep) == float ((word >> 8) & 255) / 255.f);
    return value;
  };
  const auto kept = use (40), lost = use (80), faint = use (120);
  MOPPE_CHECK (kept.wear == lost.wear && kept.wear > faint.wear);
  MOPPE_CHECK (lost.upkeep == proportion_t {} && faint.upkeep > lost.upkeep);
  MOPPE_CHECK (kept.upkeep > faint.upkeep);
  MOPPE_CHECK_NEAR (number (kept.wear), .575f, .002f);
  MOPPE_CHECK_NEAR (number (kept.upkeep), .775f, .002f);
  const auto track = use (160), road = use (200);
  MOPPE_CHECK (road.upkeep > track.upkeep && road.wear > track.wear);
  MOPPE_CHECK (kept.print == TreadPrint::Bike && lost.print == kept.print);
  MOPPE_CHECK (faint.print == TreadPrint::Sole);
  MOPPE_CHECK (track.print == TreadPrint::Pair && road.print == track.print);
  MOPPE_CHECK (surface.tread_use ({}) == TreadUse {});

  // Adding a walk, drive, circuit and graded run moves the metadata
  // directory. Each must still have its own reading and contact.
  const auto line = [] (float z) {
    return std::array { plan_position (100.f, z), plan_position (160.f, z) };
  };
  surface.add_footpath (line (240));
  surface.add_driveway (line (280));
  surface.add_circuit (std::array { plan_position (100, 320),
                                    plan_position (160, 320),
                                    plan_position (130, 350) });
  DownhillRun lap;
  lap.points = { plan_position (100, 400), plan_position (160, 400) };
  lap.heights.assign (2, elevation (20));
  lap.outslope.resize (2);
  surface.add_downhill (lap);
  surface.add_tunnel_bore (line (440), lap.heights, 4.f * u::m);
  // Same width and upkeep, but the second course is a rally stage.
  lap.points = { plan_position (100, 480), plan_position (160, 480) };
  lap.rally = true;
  surface.add_downhill (lap);
  MOPPE_CHECK (use (400).print == TreadPrint::Bike);
  MOPPE_CHECK (use (480).print == TreadPrint::Pair);
  MOPPE_CHECK (kept == use (40) && lost == use (80));
  MOPPE_CHECK (track == use (160) && road == use (200));
  const auto walk = use (240), drive = use (280), circuit = use (320);
  MOPPE_CHECK (walk.print == TreadPrint::Sole);
  MOPPE_CHECK (drive.print == TreadPrint::Pair);
  MOPPE_CHECK (circuit.print == TreadPrint::Bike);
  MOPPE_CHECK (walk.wear < drive.wear && drive.wear < circuit.wear);
  MOPPE_CHECK (walk.upkeep < drive.upkeep && drive.upkeep < circuit.upkeep);
  MOPPE_CHECK (number (use (400).wear) == 1.f);
  MOPPE_CHECK (number (use (400).upkeep) == 1.f);
  MOPPE_CHECK (ground_at (surface, 130, 240, 16) == 16.f);
  MOPPE_CHECK (ground_at (surface, 130, 280, 16) == 16.f);
  MOPPE_CHECK_NEAR (ground_at (surface, 130, 401.1f, 16), 19.935f, .0001f);
}

MOPPE_TEST (a_walk_is_worn_into_its_surveyed_bench) {
  for (const auto tier : { WayTier::Trail, WayTier::FaintPath })
    for (const auto tilt : { -.05f, .05f }) {
      // The path climbs east across the seam. Reverse its crossfall
      // without changing its longitudinal grade or the direction of travel.
      RoadNetwork network;
      network.roads.push_back (
        { .kind = Road::Kind::Footpath,
          .points = { plan_position (470, 80), plan_position (530, 80) },
          .heights = { elevation (18), elevation (22) },
          .traffic = 8,
          .age = 400.f * age[astronomy::Julian_year],
          .tier = tier,
          .outslope = { tilt * grade[one], tilt * grade[one] } });
      const RoadSurface surface (network, square (500));
      const auto half = meters_value (tier_spec (tier).half_width);
      // Wear is measured from the surveyed bench, tilt and all.
      for (int i = -30; i <= 30; ++i) {
        const auto across = float (i) * .05f * half;
        const auto at = plan_position (0, 80.f + across);
        const auto cut =
          surface.nearest (at, nullptr, RoadSurface::Bed::Formed);
        MOPPE_CHECK (cut.benched && cut.grade > grade_t {});
        const auto datum = 20.f + tilt * std::clamp (across, -half, half);
        MOPPE_CHECK_NEAR (
          surface_elevation_value (cut.bench_height), datum, .00003f);
        const auto worn = surface.nearest (at);
        const meters_t relief =
          terrain::roadbed_height ({ .along = worn.along,
                                     .across = worn.across,
                                     .half_width = worn.half_width,
                                     .shoulder = worn.shoulder,
                                     .ground = surface.bed_ground (worn) });
        MOPPE_CHECK_NEAR (surface_elevation_value (worn.bench_height),
                          datum + meters_value (relief),
                          .0001f);
        if (std::abs (across) < .1f)
          MOPPE_CHECK (relief < -.02f * u::m);
      }
    }
}

MOPPE_TEST (the_lighting_normal_crosses_a_road_crest_and_stops_at_a_deck) {
  Road road { .kind = Road::Kind::Road, .tier = WayTier::CountryRoad };
  for (int i = 0; i < 5; ++i)
    road.points.push_back (plan_position (960.f + 20.f * i, 50.f));
  road.heights = { elevation (80.f),
                   elevation (81.2f),
                   elevation (80.4f),
                   elevation (80.4f),
                   elevation (81.4f) };
  road.bridges = { { 2, 3 } };
  RoadNetwork network;
  network.roads = { road };
  const RoadSurface surface (network, square (1000.f), {});
  const auto left = lighting_grades (surface, 0);
  const auto right = lighting_grades (surface, 1);
  const auto deck = lighting_grades (surface, 2);
  const auto ramp = lighting_grades (surface, 3);
  const auto read = [] (std::uint32_t word) {
    return (float (word & 65535) - 32768.f) / 32767.f;
  };
  // The approach beds the gravel into the bank over its last 20 m.
  // Lighting grades must follow the altered ramp, never the level deck.
  const auto correction = number (RoadSurface::gravel / (20.f * u::m));
  const auto approach = -.04f - correction;
  MOPPE_CHECK_NEAR (read (left), .06f, .00003f);
  MOPPE_CHECK ((left >> 16) == (right & 65535));
  MOPPE_CHECK_NEAR (read (right), (.06f + approach) / 2.f, .00003f);
  MOPPE_CHECK_NEAR (read (right >> 16), approach, .00003f);
  MOPPE_CHECK (read (deck) == 0.f && read (deck >> 16) == 0.f);
  MOPPE_CHECK_NEAR (read (ramp), .05f + correction, .00003f);
  // Contact follows the actual height profile right to the joint.
  for (const auto& [x, slope] :
       { std::pair { 979.f, .06f }, std::pair { 981.f, approach } }) {
    const auto at = surface.nearest (plan_position (x, 50.f));
    MOPPE_CHECK (at.found && !at.bridge);
    MOPPE_CHECK_NEAR (number (at.grade), slope, .00003f);
  }
}

// A closed torus-wrapping loop and a turning ring both mitre smoothly across
// their 0 / n-1 seam: first and last segments share the exact half-bend
// tangent, and sampling across the inside of a climbing seam bend has no step.
MOPPE_TEST (closed_loop_road_surface_mitres_smoothly_across_seam) {
  constexpr float period = 1000.0f;
  RoadNetwork network;
  Road loop { .kind = Road::Kind::Road, .loop = true };
  // A closed loop once round x that bends 45 degrees left across the seam at
  // (0, 500) -> (1000, 500) while climbing at 5% grade into and out of it.
  // Incoming last segment arrives from (960, 480) -> (1000, 500) [dir (40,
  // 20)], outgoing first segment leaves (0, 500) -> (20, 540) [dir (20, 40)].
  loop.points = {
    plan_position (0.0f, 500.0f),    plan_position (20.0f, 540.0f),
    plan_position (250.0f, 600.0f),  plan_position (500.0f, 550.0f),
    plan_position (750.0f, 460.0f),  plan_position (960.0f, 480.0f),
    plan_position (1000.0f, 500.0f),
  };
  loop.heights = {
    elevation (50.0f), elevation (52.0f), elevation (55.0f), elevation (53.0f),
    elevation (49.0f), elevation (48.0f), elevation (50.0f),
  };
  network.roads = { loop };
  const RoadFormation formation;
  const RoadSurface surface (network, square (period), formation);
  const auto rows = surface.segment_rows ();
  constexpr std::size_t stride = RoadSurface::rows_per_segment;
  const std::size_t segs = loop.points.size () - 1;
  MOPPE_CHECK (rows.size () == segs * stride);
  MOPPE_CHECK ((lighting_grades (surface, segs - 1) >> 16) ==
               (lighting_grades (surface, 0) & 65535));

  // Incoming u = (40, 20), outgoing v = (20, 40):
  // cross = 40*40 - 20*20 = 1200, dot = 1600, lengths = 2000 => tan(t/2) = 1/3.
  const float bend_start = rows[0 * stride + 2][0];
  const float bend_end = rows[(segs - 1) * stride + 2][1];
  MOPPE_CHECK (std::fabs (bend_start - (1.0f / 3.0f)) < 1e-4f);
  MOPPE_CHECK (std::fabs (bend_end - bend_start) < 1e-6f);

  // Just either side of the bisector inside the bend (left of seam at (0, 500),
  // bisector points along (-1, 1) / sqrt(2), ~2 m inside the bend): tread
  // height must match without a step even on a climbing grade.
  const SurfaceElevation h_before =
    surface.ground (plan_position (998.536f, 501.364f), elevation (40.0f));
  const SurfaceElevation h_after =
    surface.ground (plan_position (998.636f, 501.464f), elevation (40.0f));
  MOPPE_CHECK (abs (h_after - h_before) < 0.02f * u::m);

  // A turning place closes its mitres cleanly at the seam.
  RoadNetwork open_network;
  Road spur { .kind = Road::Kind::Road };
  for (int i = 0; i <= 10; ++i) {
    spur.points.push_back (
      plan_position (200.0f + static_cast<float> (i) * 4.0f, 500.0f));
    spur.heights.push_back (elevation (50.0f));
  }
  open_network.roads = { spur };
  const RoadSurface open_surface (open_network, square (period), formation);
  const auto open_rows = open_surface.segment_rows ();
  const std::size_t spur_segs = spur.points.size () - 1;
  // The paint shader can locate both ends from any segment, including
  // a short one entirely inside the junction. Rings have no ends.
  const auto run = [] (const RoadSurface& roads, std::size_t segment) {
    return roads.index ()[2 * roads.buckets_x () * roads.buckets_z () +
                          RoadSurface::words_per_segment * segment];
  };
  MOPPE_CHECK (run (surface, 0) == 0);
  for (std::size_t i = 0; i < spur_segs; ++i)
    MOPPE_CHECK (run (open_surface, i) == 4000);

  // First turning ring immediately follows the spur's segments.
  const std::size_t ring_first = spur_segs;
  const std::size_t ring_last = spur_segs + RoadTurning::segments - 1;
  MOPPE_CHECK (open_rows.size () >= (ring_last + 1) * stride);
  for (auto i = ring_first; i <= ring_last; ++i)
    MOPPE_CHECK (run (open_surface, i) == RoadSurface::turning_code);
  const float ring_bend_a = open_rows[ring_first * stride + 2][0];
  const float ring_bend_b = open_rows[ring_last * stride + 2][1];
  // 15 degree turn, so the mitre tangent is tan(7.5 degrees).
  MOPPE_CHECK (std::fabs (ring_bend_a - 0.1316525f) < 1e-3f);
  MOPPE_CHECK (std::fabs (ring_bend_b - ring_bend_a) < 1e-5f);
}

// A closed loop's vertical profile wraps across its seam: a sharp ridge peak
// right at point 0 / n-1 is eased symmetrically without pinning to the crest
// or creating a height mismatch.
MOPPE_TEST (closed_loop_profile_eases_smoothly_across_seam) {
  constexpr std::size_t side = 100;
  constexpr moppe::meters_t step = 4.0f * u::m;
  const moppe::meters_t period = static_cast<float> (side) * step;
  std::vector<float> heights (side * side, 50.0f);
  for (std::size_t z = 0; z < side; ++z)
    for (std::size_t x = 0; x < side; ++x) {
      const moppe::meters_t fx = static_cast<float> (x) * step;
      const moppe::meters_t dx =
        abs (moppe::terrain::minimum_image_delta (fx, period));
      // A narrow 20%-slope ridge peaking at x = 0 / period.
      heights[z * side + x] =
        50.0f + std::max (0.0f, 6.0f - 0.20f * meters_value (dx));
    }
  const ElevationMap terrain =
    make_elevation_map (TerrainDomain (side, side, step, step), heights);
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);
  RoadNetwork network;
  Road loop { .kind = Road::Kind::Road, .loop = true };
  for (std::size_t i = 0; i <= side; ++i)
    loop.points.push_back (
      plan_position (static_cast<float> (i) * step, 200.0f * u::m));
  network.roads = { loop };
  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  (void)form_roads (terrain.domain (),
                    elevations (terrain),
                    network,
                    flood,
                    drainage,
                    parameters);
  const Road& formed = network.roads[0];
  const std::size_t n = formed.heights.size ();
  MOPPE_CHECK (n == side + 1);
  // Exact seam closure, eased below the 56 m sharp ridge peak (not pinned!).
  MOPPE_CHECK (formed.heights.front () == formed.heights.back ());
  MOPPE_CHECK (formed.heights.front () < elevation (55.5f));
  // Symmetry across the seam: heights[1] and heights[n - 2] match closely.
  MOPPE_CHECK (std::fabs (surface_elevation_value (formed.heights[1]) -
                          surface_elevation_value (formed.heights[n - 2])) <
               0.05f);
}

// RoadSurface spatial queries return only nearby bridges and guardrail spans,
// deduplicated and wrapping cleanly across the periodic torus seam.
MOPPE_TEST (road_surface_spatial_queries_find_local_bridges_and_guardrails) {
  constexpr moppe::meters_t period = 1000.0f * u::m;
  RoadNetwork network;
  // Road 0: west-east gravel road at z = 500 with two bridges, one at
  // x=200..220 and one crossing the torus seam at x=992..1012.
  Road road { .kind = Road::Kind::Road, .traffic = 1 };
  for (int i = 0; i <= 260; ++i) {
    road.points.push_back (
      plan_position (static_cast<float> (i) * 4.0f, 500.0f));
    road.heights.push_back (elevation (20.0f));
  }
  road.bridges = { { 50, 55 }, { 248, 253 } };
  // Road 1: paved road at z = 200 (x=180..260) and Road 2 crossing the x=0
  // seam at z = 800 (x=980..1030), both over a low drop-off so guardrails
  // are placed along them.
  Road near_guard { .kind = Road::Kind::Road, .traffic = 10 };
  for (int i = 0; i <= 20; ++i) {
    near_guard.points.push_back (
      plan_position (180.0f + static_cast<float> (i) * 4.0f, 200.0f));
    near_guard.heights.push_back (elevation (20.0f));
  }
  Road seam_guard { .kind = Road::Kind::Road, .traffic = 10 };
  for (int i = 0; i <= 15; ++i) {
    seam_guard.points.push_back (
      plan_position (980.0f + static_cast<float> (i) * 4.0f, 800.0f));
    seam_guard.heights.push_back (elevation (20.0f));
  }
  network.roads = { road, near_guard, seam_guard };
  RoadSurface surface (network, plan_extent (period, period));
  surface.place_guardrails (network,
                            [] (plan_position_t) { return elevation (10.0f); });

  // Far from all bridges -> empty.
  MOPPE_CHECK (
    surface.bridge_segments_near (plan_position (500.0f, 500.0f), 40.0f * u::m)
      .empty ());
  // Near first bridge (segments 50..54): finds all 5, none from the second.
  const auto near_b =
    surface.bridge_segments_near (plan_position (210.0f, 500.0f), 40.0f * u::m);
  MOPPE_CHECK (near_b.size () == 5);
  MOPPE_CHECK (near_b.front () == 50 && near_b.back () == 54);
  // Across the torus seam at x = 2: finds the seam bridge (segments 248..252).
  const auto seam_b =
    surface.bridge_segments_near (plan_position (2.0f, 500.0f), 40.0f * u::m);
  MOPPE_CHECK (seam_b.size () == 5);
  MOPPE_CHECK (seam_b.front () == 248 && seam_b.back () == 252);

  // Far from all guardrails -> empty.
  MOPPE_CHECK (
    surface.guardrail_spans_near (plan_position (500.0f, 500.0f), 40.0f * u::m)
      .empty ());
  // Near z = 200 guardrail: finds spans, all near z = 200.
  const auto near_g =
    surface.guardrail_spans_near (plan_position (220.0f, 200.0f), 50.0f * u::m);
  MOPPE_CHECK (!near_g.empty ());
  for (const auto& span : near_g) {
    const auto& post = surface.guardrails ()[span.run].posts[span.post];
    MOPPE_CHECK (std::fabs (plan_value (post.at).z () - 200.0f) < 10.0f);
  }
  // Across the torus seam at x = 2, z = 800: finds seam guardrail spans.
  const auto seam_g =
    surface.guardrail_spans_near (plan_position (2.0f, 800.0f), 40.0f * u::m);
  MOPPE_CHECK (!seam_g.empty ());
  for (const auto& span : seam_g) {
    const auto& post = surface.guardrails ()[span.run].posts[span.post];
    MOPPE_CHECK (std::fabs (plan_value (post.at).z () - 800.0f) < 10.0f);
  }
}

// A steep hillside dead-end spur crossing one earlier road to join another
// yields its turning pad cleanly instead of pulling its junction elevation
// off either intersecting road and carving a vertical cliff across them.
MOPPE_TEST (road_junctions_stay_flush_across_steep_spurs_and_crossings) {
  constexpr std::size_t side = 128;
  constexpr moppe::meters_t step = 4.0f * u::m;
  constexpr moppe::meters_t valley = 50.0f * u::m;
  constexpr moppe::meters_t hill_start = 260.0f * u::m;
  constexpr moppe::grade_t hill_grade = 0.18f * moppe::grade[mp_units::one];
  // Flat valley at 50 m for z <= 260, rising steeply at 18% toward south
  // (z > 260) up to ~74 m at z = 392.
  const TerrainDomain domain (side, side, step, step);
  ElevationMap terrain (domain);
  auto& terrain_heights = spatial::get<surface_elevation> (terrain);
  for (std::size_t z = 0; z < side; ++z) {
    const moppe::meters_t z_m = static_cast<float> (z) * step;
    const moppe::meters_t rise = std::max<moppe::meters_t> (
      0.0f * u::m,
      quantity_cast<mp_units::isq::length> ((z_m - hill_start) * hill_grade));
    const SurfaceElevation h = surface_elevation_point (valley + rise);
    for (std::size_t x = 0; x < side; ++x)
      terrain_heights[z * side + x] = h;
  }
  const FloodField flood =
    analyze_standing_water (terrain, surface_elevation_point (0.0f * u::m));
  const DrainageGraph drainage = analyze_drainage (terrain);

  RoadNetwork network;
  // Road 0: west-east road at z = 256 (elevation ~50 m).
  Road east_west { .kind = Road::Kind::Road };
  for (int x = 120; x <= 380; x += 4)
    east_west.points.push_back (plan_position (static_cast<float> (x), 256.0f));
  // Road 1: second west-east road at z = 248 (8 m north of Road 0, ~50 m).
  Road parallel { .kind = Road::Kind::Road };
  for (int x = 120; x <= 380; x += 4)
    parallel.points.push_back (plan_position (static_cast<float> (x), 248.0f));
  // Road 2: steep 144 m spur descending north from a dead-end turning pad on
  // the 74 m hillside (z = 392) straight across Road 0 (z = 256) to end at
  // Road 1 (z = 248).
  Road spur { .kind = Road::Kind::Road };
  for (int z = 392; z >= 248; z -= 4)
    spur.points.push_back (plan_position (256.0f, static_cast<float> (z)));
  network.roads = { east_west, parallel, spur };

  RoadFormation parameters;
  parameters.culvert_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  parameters.bridge_area = 1.0e12f * mp_units::si::metre * mp_units::si::metre;
  const RoadFormationResult built = form_roads (terrain.domain (),
                                                elevations (terrain),
                                                network,
                                                flood,
                                                drainage,
                                                parameters);
  const Road& r0 = network.roads[0];
  const Road& r1 = network.roads[1];
  const Road& r2 = network.roads[2];
  // Crossing Road 0 at z = 256 (index 34) and ending on Road 1 at z = 248
  // (index 36) both match the earlier roads to within a centimetre, with no
  // vertical cliff pillar between z = 248 and z = 256.
  const std::size_t cross_i = 34;
  const std::size_t end_i = r2.points.size () - 1;
  MOPPE_CHECK (abs (r2.heights[cross_i] - r0.heights[34]) < 0.02f * u::m);
  MOPPE_CHECK (abs (r2.heights[end_i] - r1.heights[34]) < 0.02f * u::m);
  MOPPE_CHECK (abs (r2.heights[cross_i + 1] - r0.heights[34]) < 0.10f * u::m);
  // Formed ground across the whole junction block stays flush (no monolith).
  for (std::size_t z = 61; z <= 65; ++z)
    for (std::size_t x = 62; x <= 66; ++x)
      MOPPE_CHECK (abs (built.heights[z * side + x] - elevation (50.0f)) <
                   0.50f * u::m);
  // Dead-end turning pad at z = 392 yielded to the 10% cone and stayed flat.
  MOPPE_CHECK (abs (r2.heights[0] - r2.heights[2]) < 0.05f * u::m);
  MOPPE_CHECK (built.steep_points == 0);
}

MOPPE_TEST (road_surface_queries_guard_nan_and_huge_extents) {
  constexpr meters_t period = 256.0f * u::m;
  RoadNetwork network;
  Road road { .kind = Road::Kind::Road };
  for (int i = 0; i <= 10; ++i) {
    road.points.push_back (
      plan_position (40.0f + static_cast<float> (i) * 10.0f, 128.0f));
    road.heights.push_back (elevation (50.0f));
  }
  road.bridges.push_back ({ .first = 2, .last = 5 });
  network.roads = { road };
  const RoadSurface surface (
    network, square (meters_value (period)), RoadFormation {});
  const meters_t nan_m = std::numeric_limits<float>::quiet_NaN () * u::m;
  const meters_t inf_m = std::numeric_limits<float>::infinity () * u::m;

  MOPPE_CHECK (!surface.nearest (plan_position (nan_m, 128.0f * u::m)).found);
  MOPPE_CHECK (!surface.nearest (plan_position (inf_m, 128.0f * u::m)).found);
  MOPPE_CHECK (
    surface
      .bridge_segments_near (plan_position (nan_m, 128.0f * u::m), 30.0f * u::m)
      .empty ());
  MOPPE_CHECK (
    surface.bridge_segments_near (plan_position (80.0f, 128.0f), nan_m)
      .empty ());
  const auto all_bridges =
    surface.bridge_segments_near (plan_position (80.0f, 128.0f), inf_m);
  MOPPE_CHECK (!all_bridges.empty ());
  MOPPE_CHECK (
    surface.guardrail_spans_near (plan_position (nan_m, 128.0f * u::m), inf_m)
      .empty ());
}

MOPPE_TEST (shared_hikes_leave_one_bench_and_keep_real_forks) {
  const auto path = [] (std::vector<plan_position_t> line) {
    Road road { .kind = Road::Kind::Footpath,
                .points = std::move (line),
                .tier = WayTier::Trail };
    road.heights.assign (road.points.size (), elevation (120.f));
    road.outslope.resize (road.points.size ());
    return road;
  };
  const auto main = path ({ plan_position (440.f, 100.f),
                            plan_position (460.f, 100.f),
                            plan_position (490.f, 100.f),
                            plan_position (520.f, 100.f),
                            plan_position (540.f, 100.f) });
  // The return hike visits the same junctions in the next image. Its
  // rounded approach and independently fitted height differ in between.
  auto same = path ({ plan_position (20.f, 100.f),
                      plan_position (0.f, 105.f),
                      plan_position (-40.f, 100.f) });
  same.heights[1] = elevation (118.f);
  RoadNetwork network;
  network.roads = { main, same, main };
  const auto one = consolidate_trails (network, square (500.f));
  MOPPE_CHECK (one.roads == std::vector<Road> { main });
  MOPPE_CHECK (consolidate_trails (one, square (500.f)) == one);

  const auto distinct = [&] (Road alternate) {
    RoadNetwork pair;
    pair.roads = { main, std::move (alternate) };
    MOPPE_CHECK (consolidate_trails (pair, square (500.f)) == pair);
  };
  auto fork = same;
  fork.points.back () = plan_position (-40.f, 102.f);
  distinct (fork);
  auto detour = same;
  detour.points[1] = plan_position (0.f, 126.f);
  distinct (detour);
  auto bridge = same;
  bridge.bridges.push_back ({ .first = 0, .last = 1 });
  distinct (bridge);
  auto faint = same;
  faint.tier = WayTier::FaintPath;
  distinct (faint);
  auto informal = same;
  informal.outslope.clear ();
  distinct (informal);
  network.roads.back () = path ({ same.points[1], plan_position (0.f, 150.f) });
  MOPPE_CHECK (consolidate_trails (network, square (500.f)) == network);
}

MOPPE_TEST (site_treads_leave_the_whole_cut_of_a_crossing_trail) {
  Road trail { .kind = Road::Kind::Footpath,
               .points = { plan_position (470.f, 80.f),
                           plan_position (530.f, 80.f) },
               .heights = { elevation (20.f), elevation (21.f) },
               .tier = WayTier::Trail };
  trail.outslope.assign (2, .06f * grade[one]);
  RoadNetwork network;
  network.roads = { trail };
  const RoadSurface before (network, square (500.f));
  auto after = before;
  after.add_footpath (
    std::array { plan_position (-4.f, 70.f), plan_position (4.f, 90.f) });
  for (int i = -36; i <= 36; ++i) {
    const auto p = plan_position (i * .1f, 80.f + i * .25f);
    for (const auto raw : { elevation (18.f), elevation (23.f) })
      MOPPE_CHECK (after.ground (p, raw) == before.ground (p, raw));
  }
  const auto far = after.nearest (plan_position (4.f, 90.f));
  MOPPE_CHECK (far.found && !far.benched && abs (far.across) < .01f * u::m);
}

MOPPE_TEST (two_benches_cross_without_a_step_along_their_bisector) {
  const auto bench = [] (plan_position_t a, plan_position_t b, float h) {
    Road road { .kind = Road::Kind::Footpath,
                .points = { a, b },
                .heights = { elevation (h), elevation (h) },
                .tier = WayTier::Trail };
    road.outslope.resize (2);
    return road;
  };
  // Two independently graded arms meet on the map seam. Neither may
  // hand the rider a two-metre cliff at a change of nearest segment.
  RoadNetwork network;
  network.roads = {
    bench (plan_position (470.f, 80.f), plan_position (530.f, 80.f), 21.f),
    bench (plan_position (0.f, 30.f), plan_position (0.f, 130.f), 19.f)
  };
  for (int order = 0; order < 2; ++order) {
    const RoadSurface surface (network, square (500.f));
    MOPPE_CHECK_NEAR (
      formed_at (surface, plan_position (0.f, 80.f), elevation (10.f)),
      20.f,
      .001f);
    MOPPE_CHECK_NEAR (
      formed_at (surface, plan_position (5.f, 80.f), elevation (10.f)),
      21.f,
      .001f);
    MOPPE_CHECK_NEAR (
      formed_at (surface, plan_position (0.f, 75.f), elevation (10.f)),
      19.f,
      .001f);
    for (const float side : { 1.f, -1.f }) {
      auto last = ground_at (surface, 0.f, 81.f, 10.f);
      for (int i = 1; i <= 80; ++i) {
        const auto now = ground_at (surface, side * .05f * i, 81.f, 10.f);
        MOPPE_CHECK (std::abs (now - last) < .08f);
        last = now;
      }
    }
    std::ranges::reverse (network.roads);
  }
}

MOPPE_TEST (overlapping_tracks_keep_pavement_and_bridge_decks) {
  Road track { .kind = Road::Kind::Road, .tier = WayTier::ForestTrack };
  track.points = { plan_position (180.0f, 102.0f),
                   plan_position (80.0f, 102.0f) };
  track.heights = { elevation (20.0f), elevation (20.0f) };
  Road main { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  main.points = { plan_position (100.0f, 100.0f),
                  plan_position (120.0f, 100.0f),
                  plan_position (140.0f, 100.0f),
                  plan_position (160.0f, 100.0f) };
  main.heights.assign (4, elevation (21.0f));
  main.bridges.push_back ({ .first = 1, .last = 2 });
  for (bool reverse : { false, true }) {
    RoadNetwork network;
    network.roads = { track, main };
    if (reverse)
      std::swap (network.roads[0], network.roads[1]);
    const RoadSurface surface (network, square (500.0f));
    const auto at = [&] (float x, float z = 102.0f) {
      return surface.nearest (plan_position (x, z));
    };
    MOPPE_CHECK (at (99.9f).tier == WayTier::ForestTrack);
    MOPPE_CHECK (at (119.9f).paved);
    MOPPE_CHECK (at (120.1f).bridge);
    MOPPE_CHECK (at (136.0f, 103.9f).bridge);
    MOPPE_CHECK (at (140.1f).paved);
    MOPPE_CHECK (at (160.1f).tier == WayTier::ForestTrack);
    MOPPE_CHECK (at (132.0f, 106.0f).tier == WayTier::ForestTrack);
    MOPPE_CHECK (surface.ground (plan_position (130.0f, 102.0f),
                                 elevation (10.0f)) == elevation (21.0f));
  }
}

MOPPE_TEST (pavement_owns_outside_of_bend_over_dirt) {
  Road turn { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  turn.points = { plan_position (100.0f, 100.0f),
                  plan_position (120.0f, 100.0f),
                  plan_position (120.0f, 120.0f) };
  turn.heights.assign (3, elevation (21.0f));
  Road track { .kind = Road::Kind::Road, .tier = WayTier::ForestTrack };
  track.points = { plan_position (80.0f, 99.0f),
                   plan_position (160.0f, 99.0f) };
  track.heights = { elevation (20.0f), elevation (20.0f) };
  RoadNetwork network;
  network.roads = { track, turn };
  const RoadSurface surface (network, square (500.0f));
  for (float x : { 119.9f, 120.2f, 121.0f, 121.6f })
    MOPPE_CHECK (surface.nearest (plan_position (x, 99.0f)).paved);
}

MOPPE_TEST (tiered_bridges_match_way_tier_deck_widths) {
  RoadNetwork network;
  const auto make_way = [] (Road::Kind kind, WayTier tier, meters_t z) {
    Road r { .kind = kind, .tier = tier };
    for (meters_t x = 100.0f * u::m; x <= 200.0f * u::m; x += 5.0f * u::m) {
      r.points.push_back (plan_position (x, z));
      r.heights.push_back (elevation (50.0f));
    }
    r.bridges.push_back ({ .first = 6, .last = 14 });
    return r;
  };
  network.roads = {
    make_way (Road::Kind::Road, WayTier::Highway, 100.0f * u::m),
    make_way (Road::Kind::Road, WayTier::ForestTrack, 200.0f * u::m),
    make_way (Road::Kind::Footpath, WayTier::Trail, 300.0f * u::m),
    make_way (Road::Kind::Road, WayTier::CountryRoad, 350.0f * u::m),
    make_way (Road::Kind::Road, WayTier::CountryRoad, 400.0f * u::m),
  };
  network.roads.back ().traffic = 10; // Only the busier country road is paved.
  const RoadSurface surface (network, square (500.0f), RoadFormation {});
  const SurfaceElevation bed = elevation (40.0f);
  const SurfaceElevation deck = elevation (50.0f);
  const auto sample = [&] (meters_t x, meters_t z) {
    return surface.ground (plan_position (x, z), bed);
  };

  // The collision patch and local route use this same deck, including
  // its width, in the local image of the crossing.
  for (const auto& road : network.roads) {
    const auto here =
      road.points[10] + plan_displacement (500.f * u::m, meters_t {});
    const auto centre = surface.nearest (here);
    MOPPE_CHECK (centre.bridge && centre.tier == road.tier);
    const auto piece = surface.deck (centre.segment, here);
    if (road.kind == Road::Kind::Road) {
      const auto approach = surface.nearest (road.points[4]);
      MOPPE_CHECK (centre.paved == approach.paved);
      MOPPE_CHECK (centre.half_width == approach.half_width);
      MOPPE_CHECK (piece.half_width == approach.half_width + approach.shoulder);
    }
    MOPPE_CHECK (piece.half_width == centre.half_width + centre.shoulder);
    MOPPE_CHECK (abs (x_of (piece.a) - x_of (here)) <= 5.f * u::m);
    MOPPE_CHECK (abs (x_of (piece.b) - x_of (here)) <= 5.f * u::m);
    MOPPE_CHECK (z_of (piece.a) == z_of (here));
    MOPPE_CHECK (y_of (piece.a) == 50.f * u::m);
  }

  // The shoulder stays on the deck all the way to the kerb.
  MOPPE_CHECK (abs (sample (150.0f * u::m, 105.4f * u::m) - deck) <
               0.25f * u::m);
  MOPPE_CHECK (sample (150.0f * u::m, 105.5f * u::m) == bed);

  MOPPE_CHECK (abs (sample (150.0f * u::m, 202.2f * u::m) - deck) <
               0.25f * u::m);
  MOPPE_CHECK (sample (150.0f * u::m, 202.35f * u::m) == bed);

  // Hiking trail footbridge: 0.78 m half-width supported even on a footpath,
  // 1.15 m drops to riverbed.
  MOPPE_CHECK (abs (sample (150.0f * u::m, 300.7f * u::m) - deck) <
               0.25f * u::m);
  MOPPE_CHECK (sample (150.0f * u::m, 301.15f * u::m) == bed);
}

MOPPE_TEST (a_reverse_route_uses_the_same_bridge_across_the_world_seam) {
  Road main { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  for (int x = 440; x <= 560; x += 10) {
    main.points.push_back (plan_position (x * u::m, 100.f * u::m));
    main.heights.push_back (elevation (22.f));
  }
  main.bridges.push_back ({ .first = 4, .last = 8 });
  Road track { .kind = Road::Kind::Road, .tier = WayTier::ForestTrack };
  // The track follows the highway but has a longer, higher bridge,
  // with different endpoints and segment spacing on both banks.
  for (int x = 60; x >= -60; x -= 30) {
    track.points.push_back (plan_position (x * u::m, 101.f * u::m));
    track.heights.push_back (elevation (24.f));
  }
  track.bridges.push_back ({ .first = 1, .last = 3 });
  for (const std::size_t wide : { 0u, 1u }) {
    RoadNetwork network;
    network.roads = { main, track };
    if (wide)
      std::swap (network.roads[0], network.roads[1]);
    const RoadSurface surface (network, square (500.f));
    MOPPE_CHECK (surface.shared_deck (1 - wide, 1));
    MOPPE_CHECK (!surface.shared_deck (wide, 4));
    const auto here = plan_position (497.f, 101.f);
    const auto on = surface.nearest (here);
    MOPPE_CHECK (on.bridge && on.tier == WayTier::Highway);
    const auto link = surface.link (on);
    MOPPE_CHECK (link && link->road == wide && link->first == 5);
    MOPPE_CHECK_NEAR (ground_at (surface, -3.f, 101.f, 20.f), 22.f, .001f);
    MOPPE_CHECK (surface.nearest (plan_position (25.f, 101.f)).paved);
    const auto decks = surface.bridge_segments_near (here, 40.f * u::m);
    MOPPE_CHECK (decks.size () == 4);
    for (auto s : decks)
      MOPPE_CHECK (surface.deck (s, here).half_width == 5.45f * u::m);
  }
  const auto independent = [&] (std::vector<plan_position_t> line) {
    RoadNetwork network;
    track.points = std::move (line);
    track.heights.assign (track.points.size (), elevation (24.f));
    track.bridges = { { .first = 0,
                        .last = static_cast<std::uint32_t> (
                          track.points.size () - 1) } };
    network.roads = { main, track };
    const RoadSurface surface (network, square (500.f));
    return !surface.shared_deck (1, 0) && !surface.shared_deck (0, 4);
  };
  MOPPE_CHECK (independent (
    { plan_position (-25.f, 107.f), plan_position (25.f, 107.f) }));
  MOPPE_CHECK (
    independent ({ plan_position (0.f, 97.f), plan_position (0.f, 103.f) }));
  MOPPE_CHECK (independent ({ plan_position (25.f, 101.f),
                              plan_position (0.f, 101.f),
                              plan_position (-25.f, 110.f) }));
}

// A highway sampled every twelve degrees, across the map seam. The
// shoulders, wheel contact and paint should turn together even halfway
// between stations, where the survey chord cuts 28 cm off the bend.
MOPPE_TEST (the_whole_road_follows_the_arc_between_survey_stations) {
  constexpr auto r = 52.f;
  const auto point = [=] (float degrees, float aside) {
    const auto angle = degrees * .01745329252f;
    return plan_position (1000.f + (r - aside) * std::sin (angle),
                          550.f - (r - aside) * std::cos (angle));
  };
  Road road { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  for (int i = -4; i <= 4; ++i) {
    road.points.push_back (point (i * 12.f, 0.f));
    road.heights.push_back (elevation (100.f + .6f * i));
  }
  RoadNetwork net;
  net.roads.push_back (road);
  const RoadSurface surface (net, square (1000.f));
  for (const auto offset : { -3.8f, 0.f, 3.8f }) {
    auto last = surface.nearest (point (-32.25f, offset));
    for (int i = -128; i <= 128; ++i) {
      const auto angle = i * .25f;
      const auto at = surface.nearest (point (angle, offset));
      MOPPE_CHECK (at.found && at.paved);
      MOPPE_CHECK_NEAR (meters_value (at.across), offset, .004f);
      MOPPE_CHECK (at.along > last.along);
      MOPPE_CHECK (length (plan_value (at.direction) -
                           plan_value (last.direction)) < .007f);
      MOPPE_CHECK_NEAR (
        surface_elevation_value (at.centre), 100.f + angle * .05f, .002f);
      last = at;
    }
  }
}

MOPPE_TEST (a_trail_eases_a_single_turn_up_to_a_fixed_fork) {
  // Two nearly six metre legs meet at 45 degrees. Only one end
  // of each span turns. Both reach the same tangent at the fork.
  const auto fork = plan_position (128.f, 72.f);
  RoadSurface path ({}, square (256.f));
  path.add_footpath (std::array {
    plan_position (122.14f, 72.f), fork, plan_position (132.14f, 76.14f) });
  const auto before = path.nearest (plan_position (127.98f, 71.992f));
  const auto after = path.nearest (plan_position (128.02f, 72.008f));
  MOPPE_CHECK (length (plan_value (before.direction) -
                       plan_value (after.direction)) < .03f);
  MOPPE_CHECK (abs (path.nearest (fork).across) < .001f * u::m);
  const auto bow = path.nearest (plan_position (126.04667f, 71.64f));
  MOPPE_CHECK (abs (bow.across) < .003f * u::m);
}

// A club lap has much shorter chords than the highway above. Use
// the same curve for a signed bank, a walking path and a faint path.
MOPPE_TEST (short_survey_spans_keep_the_path_and_its_bank_together) {
  const auto point = [] (float angle, float aside) {
    const auto a = angle * .01745329252f;
    return plan_position (1000.f + (10.f - aside) * std::sin (a),
                          550.f - (10.f - aside) * std::cos (a));
  };
  DownhillRun lap;
  for (int i = -4; i <= 4; ++i) {
    lap.points.push_back (point (i * 11.f, 0.f));
    lap.heights.push_back (elevation (100.f));
    lap.outslope.push_back (.05f * grade[one]);
  }
  enum Kind { banked, walk, faint };
  for (const auto kind : { banked, walk, faint }) {
    RoadNetwork network;
    if (kind == faint)
      network.roads.push_back ({ .kind = Road::Kind::Footpath,
                                 .points = lap.points,
                                 .heights = lap.heights,
                                 .tier = WayTier::FaintPath });
    RoadSurface trail (network, square (1000.f));
    if (kind == banked)
      trail.add_downhill (lap);
    if (kind == walk)
      trail.add_footpath (lap.points);
    for (const auto across : { -.32f, 0.f, .32f }) {
      auto last = trail.nearest (point (-27.75f, across));
      for (int i = -110; i <= 110; ++i) {
        const auto here = point (i * .25f, across);
        const auto at = trail.nearest (here);
        MOPPE_CHECK (at.found && at.kind == Road::Kind::Footpath);
        MOPPE_CHECK (at.benched == (kind == banked));
        MOPPE_CHECK_NEAR (meters_value (at.across), across, .002f);
        MOPPE_CHECK (at.along > last.along);
        MOPPE_CHECK (length (plan_value (at.direction) -
                             plan_value (last.direction)) < .007f);
        if (at.benched)
          MOPPE_CHECK_NEAR (surface_elevation_value (at.bench_height),
                            100.f + .05f * across,
                            .002f);
        last = at;
      }
    }
  }
}

MOPPE_TEST (driveway_turns_begin_at_the_actual_public_shoulder) {
  // The passing road and its drive each cross a different seam.
  for (const auto tier :
       { WayTier::ForestTrack, WayTier::CountryRoad, WayTier::Highway }) {
    RoadNetwork network;
    network.roads.push_back (
      { .points = { plan_position (468, 499), plan_position (532, 499) },
        .heights = { elevation (20), elevation (20) },
        .tier = tier });
    for (const int sign : { -1, 1 }) {
      RoadSurface surface (network, square (500));
      const auto z = 499.f + sign * .625f;
      const auto first =
        surface.segment_rows ().size () / RoadSurface::rows_per_segment;
      const std::array drive { plan_position (500, z),
                               plan_position (503, z + sign * 4),
                               plan_position (512, z + sign * 16) };
      surface.add_driveway (drive);
      // Relocating the directory for another path must retain the
      // entrance, and only on the first segment of the drive.
      surface.add_footpath (drive);
      const auto start = 2 * surface.buckets_x () * surface.buckets_z () +
                         first * RoadSurface::words_per_segment;
      const auto word = surface.index ()[start + 3];
      const auto& spec = tier_spec (tier);
      const auto exit =
        (spec.half_width + .75f * spec.shoulder - .625f * u::m) * 1.25f;
      MOPPE_CHECK_NEAR (float (word >> 24) / 32.f, meters_value (exit), .016f);
      MOPPE_CHECK (((word >> 16) & 255) == std::uint32_t (TreadPrint::Pair));
      for (int i = 1; i < 4; ++i)
        MOPPE_CHECK (
          (surface.index ()[start + i * RoadSurface::words_per_segment + 3] >>
           24) == 0);
    }
  }
}

MOPPE_TEST (site_treads_keep_corners_and_endpoints_when_packed) {
  std::vector<plan_position_t> line;
  for (int i = 0; i <= 100; ++i)
    line.push_back (plan_position (980.f + i, 110.f));
  line.push_back (plan_position (1080, 112));
  RoadSurface surface (RoadNetwork {}, square (1000.f));
  surface.add_driveway (line);
  MOPPE_CHECK (surface.segment_rows ().size () <
               25 * RoadSurface::rows_per_segment);
  for (auto p : line) {
    const auto lane = surface.nearest (p);
    MOPPE_CHECK (lane.found && !lane.benched);
    MOPPE_CHECK_NEAR (meters_value (lane.across), 0.f, .001f);
  }
  const auto cap = surface.nearest (plan_position (80, 113));
  MOPPE_CHECK_NEAR (meters_value (cap.along), 102.f, .001f);
  MOPPE_CHECK_NEAR (meters_value (abs (cap.across)), 1.f, .001f);
}

MOPPE_TEST (a_bent_bridge_carries_the_road_arc_across_the_map_seam) {
  Road road { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  for (int i = -4; i <= 4; ++i) {
    const auto angle = i * .20943951f * u::rad;
    road.points.push_back (
      plan_position ((1000.f + 52.f * libm::sin (angle)) * u::m,
                     (550.f - 52.f * libm::cos (angle)) * u::m));
    road.heights.push_back (elevation (100.f + .6f * i));
  }
  road.bridges.push_back ({ .first = 1, .last = 7 });
  RoadNetwork net;
  net.roads.push_back (std::move (road));
  const RoadSurface surface (net, square (1000.f));
  std::vector<RoadSurface::DeckPiece> parts;
  const auto here = plan_position (0.f, 498.f);
  for (std::size_t k = 1; k < 7; ++k)
    surface.append_deck (parts, 0, k, here);
  MOPPE_CHECK (parts.size () > 6);
  for (std::size_t i = 0; i < parts.size (); ++i) {
    const auto& piece = parts[i];
    if (i) {
      const auto& prev = parts[i - 1];
      MOPPE_CHECK (hypot (plan (piece.deck.a) - plan (prev.deck.b)) <
                   .001f * u::m);
      MOPPE_CHECK (length (direction_value (piece.side_a) -
                           direction_value (prev.side_b)) < .0001f);
    }
    const auto a = plan (piece.deck.a), b = plan (piece.deck.b);
    const auto mid = a + .5f * (b - a);
    const auto sample = surface.nearest (mid);
    MOPPE_CHECK (sample.bridge && abs (sample.across) < .014f * u::m);
    MOPPE_CHECK_NEAR (
      surface_elevation_value (sample.centre),
      meters_value (.5f * (y_of (piece.deck.a) + y_of (piece.deck.b))),
      .003f);
    // A clipped junction stays open across all subdivisions.
    const auto rail =
      piece.clip ({ 1, .3f * blend_weight[one], .7f * blend_weight[one] });
    const auto share = number (piece.last - piece.first);
    if (!rail) {
      MOPPE_CHECK (number (piece.last) <= .3f || number (piece.first) >= .7f);
      continue;
    }
    const auto start = number (piece.first);
    MOPPE_CHECK_NEAR (
      start + number (rail->first) * share, std::max (.3f, start), .00001f);
    MOPPE_CHECK_NEAR (start + number (rail->last) * share,
                      std::min (.7f, number (piece.last)),
                      .00001f);
  }
}

MOPPE_TEST (an_unsealed_road_is_rutted_and_edged_with_turf) {
  for (const auto tier : { WayTier::CountryRoad, WayTier::ForestTrack }) {
    Road road { .kind = Road::Kind::Road, .tier = tier };
    for (int x = 20; x <= 100; x += 4) {
      road.points.push_back (plan_position (x * u::m, 50.f * u::m));
      road.heights.push_back (elevation (10.f));
    }
    road.bridges.push_back ({ .first = 12, .last = 15 });
    RoadNetwork network;
    network.roads.push_back (std::move (road));
    const RoadSurface surface (network, square (160.f));
    const bool track = tier == WayTier::ForestTrack;
    const auto wheel = (track ? 0.78f : 0.95f) * u::m;
    const auto half = tier_spec (tier).half_width;
    const auto shoulder = tier_spec (tier).shoulder;
    const auto sample = [&] (meters_t x, meters_t z) {
      return surface.ground (plan_position (x, 50.f * u::m + z),
                             elevation (8.f));
    };
    const auto layer = [&] (meters_t x, meters_t z) {
      const auto crown = number (surface.formation ().crown);
      return meters_t (sample (x, z) - elevation (10.f)) +
             crown * std::min (half, abs (z));
    };
    constexpr auto mm = 0.001f * u::m;
    // The mean section over the open stretch. Each part wanders.
    meters_t rut {}, middle {}, turf {}, deepest {};
    int count = 0;
    // It starts beyond the turning circle at the road's end.
    for (meters_t x = 32.f * u::m; x < 62.f * u::m; x += .25f * u::m)
      for (const auto side : { -1.f, 1.f }) {
        meters_t bottom = layer (x, side * wheel);
        for (int i = -24; i <= 24; ++i)
          bottom = std::min (bottom, layer (x, side * wheel + i * .01f * u::m));
        rut += bottom;
        deepest = std::min (deepest, bottom);
        middle += layer (x, side * .15f * u::m);
        turf += layer (x, side * (half + .05f * u::m));
        ++count;
        MOPPE_CHECK (abs (layer (x, side * (half + shoulder))) < mm);
      }
    const auto drop = (middle - rut) / float (count);
    MOPPE_CHECK (drop > 50 * mm && drop < 140 * mm);
    MOPPE_CHECK (deepest > -.24f * u::m);
    MOPPE_CHECK ((turf - middle) / float (count) > 30 * mm);
    // The ruts run out level onto the deck.
    for (auto x : { 68.f * u::m, 80.f * u::m })
      MOPPE_CHECK (abs (sample (x - 10 * mm, {}) - sample (x + 10 * mm, {})) <
                   mm);
  }
}

namespace {
  constexpr proportion_t none {}, full = 1.f * proportion[one];
  constexpr terrain::BedGround mire { .damp = full, .stone = none };
  constexpr terrain::BedGround heath { .damp = none, .stone = none };
  constexpr terrain::BedGround granite { .damp = none,
                                         .stone = full,
                                         .rock = full };
  constexpr terrain::BedGround spruces { .stone = none, .wood = full };

  // How deep the middle of a way lies on average, and how rough it is.
  struct Hollow {
    meters_t depth {}, spread {};
  };
  Hollow hollow (meters_t half_width, const terrain::BedGround& ground) {
    meters_t sum {}, low = 1.f * u::m, high = -1.f * u::m;
    constexpr int n = 1200;
    for (int i = 0; i < n; ++i) {
      const auto h =
        terrain::roadbed_height ({ .along = float (i) * .31f * u::m,
                                   .across = {},
                                   .half_width = half_width,
                                   .shoulder = .25f * u::m,
                                   .ground = ground });
      sum += h;
      low = std::min (low, h);
      high = std::max (high, h);
    }
    return { -sum / float (n), high - low };
  }
}

MOPPE_TEST (a_worn_bed_has_no_cliffs_under_a_wheel) {
  // The steepest things in it are the crumbling edge of the turf, about
  // as steep as earth stands, and the round back of a root. Step 1.6 cm
  // at a time, at the start of a way and 90 km along it.
  for (const auto start : { 0.f * u::m, 90000.f * u::m })
    for (const auto half :
         { .45f * u::m, .85f * u::m, 1.8f * u::m, 3.f * u::m })
      for (const auto& ground :
           { terrain::BedGround {}, mire, heath, granite, spruces })
        for (meters_t across = -1.f * half; across < half;
             across += .231f * half) {
          terrain::BedSite site { .along = start,
                                  .across = across,
                                  .half_width = half,
                                  .shoulder = .25f * half,
                                  .ground = ground };
          meters_t last = terrain::roadbed_height (site);
          for (int i = 1; i < 400; ++i) {
            site.along = start + float (i) * .015625f * u::m;
            const meters_t next = terrain::roadbed_height (site);
            MOPPE_CHECK (abs (next - last) < .034f * u::m);
            MOPPE_CHECK (abs (next) < .42f * u::m);
            last = next;
          }
        }
}

MOPPE_TEST (a_way_changes_little_by_little_as_it_narrows) {
  // There is no width at which a road turns into a track or a track
  // into a path. The steepest change is a turf edge passing by.
  for (const auto& ground : { terrain::BedGround {}, mire, granite, spruces })
    for (const auto along : { 3.7f * u::m, 41.3f * u::m, 977.f * u::m })
      for (const auto across : { 0.f * u::m, .35f * u::m, -.8f * u::m }) {
        terrain::BedSite site { .along = along,
                                .across = across,
                                .half_width = .4f * u::m,
                                .shoulder = .4f * u::m,
                                .ground = ground };
        meters_t last = terrain::roadbed_height (site);
        for (; site.half_width < 3.4f * u::m; site.half_width += .004f * u::m) {
          const meters_t next = terrain::roadbed_height (site);
          MOPPE_CHECK (abs (next - last) < .010f * u::m);
          last = next;
        }
      }
}

MOPPE_TEST (a_walk_is_worn_by_what_it_crosses) {
  constexpr auto half = .85f * u::m;
  const auto bog = hollow (half, mire), sand = hollow (half, heath);
  const auto rock = hollow (half, granite), roots = hollow (half, spruces);
  // Peat gives way most, dry sand is dug out, bare rock is not.
  MOPPE_CHECK (bog.depth > 1.2f * sand.depth);
  MOPPE_CHECK (sand.depth > .03f * u::m);
  MOPPE_CHECK (abs (rock.depth) < .015f * u::m);
  // The same soil without the trees has nothing standing up in it.
  auto open = spruces;
  open.wood = {};
  MOPPE_CHECK (roots.spread > hollow (half, open).spread + .02f * u::m);
}

MOPPE_TEST (a_late_footpath_preserves_road_links_ramps_and_junctions) {
  Road main { .tier = WayTier::Highway };
  main.points = { plan_position (220, 128),
                  plan_position (292, 128),
                  plan_position (320, 128),
                  plan_position (370, 128) };
  main.heights.assign (4, elevation (50));
  main.bridges.push_back ({ .first = 1, .last = 2 });
  Road spur { .tier = WayTier::CountryRoad };
  spur.points = { plan_position (0, 128), plan_position (0, 192) };
  spur.heights = { elevation (50), elevation (56) };
  RoadNetwork network;
  network.roads = { main, spur };
  RoadSurface surface (network, square (256));
  const auto original = surface;
  const std::array path { plan_position (214, 143),
                          plan_position (274, 143),
                          plan_position (274, 116) };
  surface.add_footpath (path);
  const auto tread = plan_position (242, 143);
  const auto on = surface.nearest (tread);
  MOPPE_CHECK (on.found && on.kind == Road::Kind::Footpath);
  MOPPE_CHECK (!surface.link (on));
  MOPPE_CHECK (surface.ground (tread, elevation (51)) == elevation (51));
  // Sample both through and beside the T, over the seam and the deck.
  for (int x = -24; x < 97; x += 2)
    for (int z = 124; z <= 135; ++z) {
      const auto p = plan_position (float (x), float (z));
      const auto a = original.nearest (p), b = surface.nearest (p);
      if (!a.found || abs (a.across) > a.half_width)
        continue;
      MOPPE_CHECK (b.found && a.segment == b.segment && a.bridge == b.bridge);
      MOPPE_CHECK (original.ground (p, elevation (42)) ==
                   surface.ground (p, elevation (42)));
      const auto old = original.link (a), now = surface.link (b);
      MOPPE_CHECK (old && now && old->road == now->road &&
                   old->first == now->first);
    }
}

MOPPE_TEST (a_rising_side_road_meets_the_whole_paved_width) {
  // The spur joins in the middle of a segment, across the period's
  // seam. A shared point alone leaves a step at the outside shoulder.
  Road main { .tier = WayTier::Highway };
  main.points = { plan_position (220.f, 128.f), plan_position (292.f, 128.f) };
  main.heights = { elevation (50), elevation (50) };
  for (const auto dir :
       { Vec2 (0.f, 1.f), Vec2 (.8f, .6f), Vec2 (.96f, .28f) }) {
    Road spur { .tier = WayTier::CountryRoad };
    spur.points = { plan_position (0.f, 128.f),
                    plan_position (64.f * dir.x (), 128.f + 64.f * dir.z ()) };
    spur.heights = { elevation (50), elevation (56.4f) };
    for (bool reverse : { false, true }) {
      if (reverse) {
        std::ranges::reverse (spur.points);
        std::ranges::reverse (spur.heights);
      }
      RoadNetwork network;
      network.roads = { main, spur };
      const RoadSurface surface (network, square (256.f));
      network.roads = { spur };
      const RoadSurface sole (network, square (256.f));
      constexpr auto step = .05f * u::m;
      for (const auto across : { -1.25f * u::m, 0.f * u::m, 1.25f * u::m }) {
        const auto top = [&] (meters_t along) {
          const auto at =
            plan_position (along * dir.x () - across * dir.z (),
                           128.f * u::m + along * dir.z () + across * dir.x ());
          constexpr auto formed = RoadSurface::Bed::Formed;
          const auto height = surface.ground (at, elevation (43), formed);
          if (along >= 58.f * u::m)
            MOPPE_CHECK (height == sole.ground (at, elevation (43), formed));
          return height;
        };
        auto previous = top (meters_t {});
        grade_t slope {};
        for (int i = 1; i <= 1200; ++i) {
          const auto height = top (step * i);
          const meters_t rise =
            quantity_cast<mp_units::isq::length> (height - previous);
          const auto now = quantity_cast<grade> (rise / step);
          MOPPE_CHECK (abs (now) < .24f * grade[one]);
          if (i > 1)
            MOPPE_CHECK (abs (now - slope) < .025f * grade[one]);
          previous = height;
          slope = now;
        }
      }
      const auto top = ground_at (surface, 0, 128, 43);
      MOPPE_CHECK (top == ground_at (surface, 256, 128, 43));
      MOPPE_CHECK (top > ground_at (surface, 0, 126, 43));
      MOPPE_CHECK (ground_at (surface, 0, 120, 43) == 43.f);
    }
  }
}

MOPPE_TEST (junctions_do_not_overwrite_a_deck_or_a_separate_level) {
  Road main { .tier = WayTier::Highway };
  main.points = { plan_position (60.f, 100.f), plan_position (140.f, 100.f) };
  main.heights = { elevation (50), elevation (50) };
  Road spur { .tier = WayTier::CountryRoad };
  spur.points = { plan_position (100.f, 100.f),
                  plan_position (100.f, 112.f),
                  plan_position (100.f, 118.f) };
  spur.heights = { elevation (50), elevation (51), elevation (51) };
  spur.bridges = { { .first = 1, .last = 2 } };
  RoadNetwork network;
  network.roads = { main, spur };
  const RoadSurface surface (network, square (256.f));
  network.roads = { spur };
  const RoadSurface bank (network, square (256.f));
  for (const auto z : { 111.5f, 112.f, 114.f, 117.f })
    MOPPE_CHECK (ground_at (surface, 100, z, 43) ==
                 ground_at (bank, 100, z, 43));
  main.heights = { elevation (59), elevation (59) };
  network.roads = { main, spur };
  const RoadSurface crossing (network, square (256.f));
  for (const auto z : { 106.f, 107.f, 110.f })
    MOPPE_CHECK (ground_at (crossing, 100, z, 43) ==
                 ground_at (bank, 100, z, 43));
}

MOPPE_TEST (ruts_and_crossfall_unwind_before_both_ends_of_a_bridge) {
  Road road { .tier = WayTier::ForestTrack };
  for (const auto x : { 10.f, 20.f, 26.f, 27.f, 36.f })
    road.points.push_back (plan_position (x, 50.f));
  road.heights.assign (road.points.size (), elevation (12));
  road.bridges = { { .first = 1, .last = 2 } };
  RoadNetwork network;
  network.roads = { road };
  const RoadSurface surface (network, square (100.f));
  const auto top = [&] (meters_t x, meters_t z) {
    return surface.ground (plan_position (x, 50.f * u::m + z), elevation (7));
  };
  // A track deck extends past its lane. Even its kerb meets the bank
  // flush, including when a short span limits the runout to one metre.
  constexpr auto mm = .001f * u::m;
  for (const auto x : { 20.f * u::m - mm, 26.f * u::m + mm })
    for (const auto z :
         { -.78f * u::m, .78f * u::m, -2.24f * u::m, 2.24f * u::m })
      MOPPE_CHECK (abs (top (x, z) - elevation (12)) < mm);
  for (const auto x : { 15.f * u::m, 28.f * u::m })
    MOPPE_CHECK (top (x, meters_t {}) > top (x, .78f * u::m) + 10.f * mm);
  MOPPE_CHECK (top (23.f * u::m, 2.26f * u::m) == elevation (7));
}

// A major highway facing a steep rock ridge bores a tunnel underneath
// when civil-engineering cost favours boring over climbing, keeping the
// mountain ridge above intact and punching only the portal mouths.
MOPPE_TEST (a_major_road_bores_a_tunnel_through_a_steep_ridge) {
  const TerrainDomain domain (side, side, spacing * u::m, spacing * u::m);
  ElevationMap terrain (domain);
  auto& ground = spatial::get<surface_elevation> (terrain);
  for (std::size_t z = 0; z < side; ++z) {
    for (std::size_t x = 0; x < side; ++x) {
      const meters_t fx = static_cast<float> (x) * spacing * u::m;
      const meters_t ridge =
        std::max (0.f * u::m, 28.f * u::m - 0.35f * abs (fx - 500.f * u::m));
      ground[z * side + x] = elevation (80.f) + ridge;
    }
  }
  const FloodField flood { .surface = FloodSurface (domain) };
  const DrainageGraph drainage { .readings = DrainageReadings (domain) };
  RoadNetwork network;
  Road highway { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  for (meters_t x = 100.f * u::m; x <= 900.f * u::m; x += 12.f * u::m)
    highway.points.push_back (plan_position (x, 500.f * u::m));
  network.roads.push_back (highway);
  const RoadFormation parameters;
  const auto built = form_roads (
    domain, elevations (terrain), network, flood, drainage, parameters);
  MOPPE_CHECK (built.tunnels == 1);
  const Road& formed = network.roads.front ();
  MOPPE_CHECK (formed.tunnels.size () == 1);
  const RoadTunnel tun = formed.tunnels.front ();
  MOPPE_CHECK (tun.first > 0 && tun.last > tun.first + 1 &&
               tun.last < formed.points.size () - 1);

  // The mountain peak directly over the tunnel remains intact.
  const std::size_t peak_x = static_cast<std::size_t> (500.f / spacing);
  const std::size_t peak_z = static_cast<std::size_t> (500.f / spacing);
  MOPPE_CHECK_NEAR (
    surface_elevation_value (built.heights[peak_z * side + peak_x]),
    108.f,
    0.5f);

  const RoadSurface surface (network, square (side * spacing), parameters);
  MOPPE_CHECK (surface.has_tunnels ());
  const plan_position_t mid = plan_position (500.f, 500.f);
  const RoadSample sample = surface.nearest (mid);
  MOPPE_CHECK (sample.found && sample.tunnel && sample.paved);
  MOPPE_CHECK (surface.ground (mid, elevation (108.f)) == elevation (108.f));

  const auto inside = surface.inside_tunnel (at_height (
    mid, surface_elevation_value (sample.centre) * u::m + 1.5f * u::m));
  MOPPE_CHECK (inside.has_value ());
  MOPPE_CHECK (inside->ceiling > inside->floor + 4.5f * u::m);
  MOPPE_CHECK (
    !surface.inside_tunnel (at_height (mid, 109.f * u::m)).has_value ());

  const plan_position_t portal = formed.points[tun.first];
  const SurfaceElevation portal_y = formed.heights[tun.first];
  MOPPE_CHECK (surface.portal_hole (portal, portal_y + 1.5f * u::m));
  MOPPE_CHECK (!surface.portal_hole (mid, elevation (108.f)));

  // A forest track over the exact same ridge does not justify a rock bore.
  RoadNetwork track_net;
  Road track { .kind = Road::Kind::Road, .tier = WayTier::ForestTrack };
  track.points = highway.points;
  track_net.roads.push_back (track);
  const auto built_track = form_roads (
    domain, elevations (terrain), track_net, flood, drainage, parameters);
  MOPPE_CHECK (built_track.tunnels == 0);
  MOPPE_CHECK (track_net.roads.front ().tunnels.empty ());
}

MOPPE_TEST (a_gentle_hilltop_downhill_slope_does_not_build_a_sky_portal) {
  const TerrainDomain domain (side, side, spacing * u::m, spacing * u::m);
  ElevationMap terrain (domain);
  auto& ground = spatial::get<surface_elevation> (terrain);
  for (std::size_t z = 0; z < side; ++z) {
    for (std::size_t x = 0; x < side; ++x) {
      const meters_t fx = static_cast<float> (x) * spacing * u::m;
      // Gentle downhill slope with a shallow 6 m dome on top (like a hilltop
      // crest rather than a mountain massif): must never build a tunnel.
      const meters_t slope = -0.05f * (fx - 500.f * u::m);
      const meters_t bump =
        std::max (0.f * u::m, 6.f * u::m - 0.04f * abs (fx - 500.f * u::m));
      ground[z * side + x] = elevation (180.f) + slope + bump;
    }
  }
  const FloodField flood { .surface = FloodSurface (domain) };
  const DrainageGraph drainage { .readings = DrainageReadings (domain) };
  RoadNetwork network;
  Road highway { .kind = Road::Kind::Road, .tier = WayTier::Highway };
  for (meters_t x = 100.f * u::m; x <= 900.f * u::m; x += 12.f * u::m)
    highway.points.push_back (plan_position (x, 500.f * u::m));
  network.roads.push_back (highway);
  const auto built = form_roads (
    domain, elevations (terrain), network, flood, drainage, RoadFormation {});
  MOPPE_CHECK (built.tunnels == 0);
  MOPPE_CHECK (network.roads.front ().tunnels.empty ());
}

MOPPE_TEST (external_railway_tunnel_bore_shares_cutouts_with_custom_vault) {
  RoadNetwork empty;
  RoadSurface surface (empty, square (1000.f));
  MOPPE_CHECK (!surface.has_tunnels ());

  std::vector<plan_position_t> pts;
  std::vector<SurfaceElevation> hs;
  for (meters_t x = 200.f * u::m; x <= 400.f * u::m; x += 20.f * u::m) {
    pts.push_back (plan_position (x, 500.f * u::m));
    hs.push_back (elevation (60.f));
  }
  surface.add_tunnel_bore (pts, hs, 3.6f * u::m, 1.4f * u::m);
  MOPPE_CHECK (surface.has_tunnels ());

  const plan_position_t mid = plan_position (300.f, 500.f);
  const auto inside = surface.inside_tunnel (at_height (mid, 66.2f * u::m));
  MOPPE_CHECK (inside.has_value ());
  // 5.4 m road crown + 1.4 m extra railway catenary clearance = 6.8 m.
  MOPPE_CHECK_NEAR (
    (inside->ceiling - inside->floor).numerical_value_in (u::m), 6.8f, 0.1f);
  MOPPE_CHECK (
    !surface.inside_tunnel (at_height (mid, 82.0f * u::m)).has_value ());

  // The lens reaches the rounded end of the spatial query before the
  // portal. Approaching head on, it still sees the full height at centre.
  for (const auto x : { 197.f, 403.f, 1197.f }) {
    const auto head =
      surface.inside_tunnel (at_height (plan_position (x, 500.f), 65.f * u::m));
    MOPPE_CHECK (head && head->across == meters_t {});
    MOPPE_CHECK (head->ceiling == inside->ceiling);
    const auto off =
      surface.inside_tunnel (at_height (plan_position (x, 501.f), 65.f * u::m));
    MOPPE_CHECK (off && off->across == 1.f * u::m);
    MOPPE_CHECK (off->ceiling < head->ceiling);
  }

  // Portal hole opens cleanly at the bore entrance up to the elevated vault.
  MOPPE_CHECK (
    surface.portal_hole (plan_position (200.f, 500.f), elevation (65.5f)));
  MOPPE_CHECK (!surface.portal_hole (mid, elevation (90.f)));

  // The near grid in an 80 km world can span almost five metres.
  // Clear a triangle across each mitre, never the length of the bore.
  const auto gap = [&] (meters_t x, meters_t z) {
    RoadSurface::DeckClearance limit;
    surface.nearest (plan_position (x, z), &limit);
    return limit.beyond;
  };
  for (const auto x : { 200.f, 400.f, 1200.f }) {
    MOPPE_CHECK (gap (x * u::m, 500.f * u::m) == meters_t {});
    MOPPE_CHECK (gap ((x - 3.f) * u::m, 500.f * u::m) == 3.f * u::m);
    MOPPE_CHECK (gap ((x + 3.f) * u::m, 500.f * u::m) == 3.f * u::m);
    MOPPE_CHECK (gap (x * u::m, 510.f * u::m) > 5.f * u::m);
  }
  MOPPE_CHECK (gap (300.f * u::m, 500.f * u::m) > 5.f * u::m);
}
