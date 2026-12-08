#include <moppe/game/cinematic_flight.hh>

#include <tests/test.hh>

#include <algorithm>
#include <vector>

using namespace moppe;

namespace {
  terrain::FloodSurface constant_flood_surface (terrain::TerrainDomain domain,
                                                std::size_t count,
                                                float level,
                                                float depth) {
    const std::vector<float> levels (count, level);
    const std::vector<float> depths (count, depth);
    return terrain::make_flood_surface (std::move (domain), levels, depths);
  }

  terrain::DrainageReadings constant_drainage_readings (
    terrain::TerrainDomain domain, std::size_t count, float slope, float area) {
    const std::vector<float> slopes (count, slope);
    const std::vector<float> areas (count, area);
    return terrain::make_drainage_readings (std::move (domain), slopes, areas);
  }

  struct FlightFixture {
    static constexpr int side = 17;
    static constexpr std::size_t count = side * side;

    map::SurfaceGeometry surface =
      map::SurfaceGeometry (terrain::TerrainDomain (
        side, side, spatial_extent_in_metres (Vec3 (1600, 0, 1600))));
    terrain::TerrainDomain grid = surface.domain ();
    terrain::FloodField flood;
    terrain::LakeCensus census;
    terrain::DrainageGraph drainage;
    terrain::RiverNetwork rivers;

    FlightFixture ()
        : flood { .surface = constant_flood_surface (grid, count, 0.1f, 0.0f),
                  .sea_level = terrain::surface_elevation_point (0.1f * u::m),
                  .has_ocean = false,
                  .ocean = std::vector<std::uint8_t> (count, 0),
                  .spill_receiver = std::vector<terrain::CellIndex> (count) },
          census (
            std::vector<terrain::WaterBodyId> (count, terrain::LakeCensus::dry),
            {}),
          drainage { .readings = constant_drainage_readings (
                       grid, count, 0.05f, 10000.0f),
                     .receiver = std::vector<terrain::CellIndex> (count) },
          rivers { .minimum_area =
                     10000.0f * mp_units::si::metre * mp_units::si::metre } {
      for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x) {
          const float peak =
            std::max (0.0f, 1.0f - std::hypot (x - 12.0f, z - 5.0f) / 7.0f);
          const float saddle =
            0.06f * std::abs (z - 11.0f) - 0.025f * std::abs (x - 7.0f);
          spatial::get<terrain::surface_elevation> (
            surface[terrain::TerrainIndex { static_cast<std::size_t> (x),
                                            static_cast<std::size_t> (z) }]) =
            moppe::terrain::surface_elevation_point (
              (0.16f + 0.55f * peak + saddle) * 240.0f * mp_units::si::metre);
          const std::size_t cell = z * side + x;
          const std::size_t next = z + 1 < side ? cell + side : cell;
          flood.spill_receiver[cell] = next;
          drainage.receiver[cell] = next;
        }
      map::rebuild_geometry (surface);

      std::vector<terrain::CellIndex> cells;
      for (int z = 1; z < 15; ++z)
        cells.push_back (z * side + 3);
      rivers.reaches.push_back (
        { .id = 0,
          .cells = cells,
          .upstream_body = terrain::no_water_body,
          .downstream_body = terrain::no_water_body,
          .downstream_ocean = false,
          .downstream_reach = terrain::RiverReach::no_id,
          .upstream_area = 40000.0f * mp_units::si::metre * mp_units::si::metre,
          .downstream_area =
            700000.0f * mp_units::si::metre * mp_units::si::metre,
          .maximum_slope = 0.2f * terrain::terrain_slope[mp_units::one] });
      rivers.waterfalls.push_back (
        { .reach_id = 0,
          .lip_cell = cells[7],
          .foot_cell = cells[8],
          .drop = 18.0f * mp_units::si::metre,
          .horizontal_distance = 100.0f * mp_units::si::metre,
          .slope = 0.18f * terrain::terrain_slope[mp_units::one],
          .contributing_area =
            400000.0f * mp_units::si::metre * mp_units::si::metre });
    }
  };

  terrain::TrailNetwork trail_fixture (const FlightFixture& fixture) {
    std::vector<terrain::CellIndex> cells;
    for (int x = 5; x <= 11; ++x)
      cells.emplace_back (5 * FlightFixture::side + x);
    for (int z = 6; z <= 11; ++z)
      cells.emplace_back (z * FlightFixture::side + 11);
    for (int x = 10; x >= 5; --x)
      cells.emplace_back (11 * FlightFixture::side + x);
    for (int z = 10; z >= 6; --z)
      cells.emplace_back (z * FlightFixture::side + 5);

    const terrain::CellIndex home = cells.front ();
    const terrain::CellIndex focus = cells[cells.size () / 2];
    terrain::TrailAlignment alignment;
    alignment.points.reserve (cells.size ());
    double alignment_length = 0.0;
    for (std::size_t i = 0; i < cells.size (); ++i) {
      const terrain::CellIndex cell = cells[i];
      const terrain::CellIndex next = cells[(i + 1) % cells.size ()];
      const float x =
        (cell.value % FlightFixture::side) *
        (fixture.grid.spacing_x ()).numerical_value_in (moppe::u::m);
      const float z =
        (cell.value / FlightFixture::side) *
        (fixture.grid.spacing_z ()).numerical_value_in (moppe::u::m);
      const float next_x =
        (next.value % FlightFixture::side) *
        (fixture.grid.spacing_x ()).numerical_value_in (moppe::u::m);
      const float next_z =
        (next.value / FlightFixture::side) *
        (fixture.grid.spacing_z ()).numerical_value_in (moppe::u::m);
      alignment.points.push_back (plan_position (x, z));
      alignment_length += std::hypot (next_x - x, next_z - z);
    }
    alignment.length = alignment_length * mp_units::si::metre;
    return { .domain = fixture.grid,
             .plan = { .home_base = home,
                       .scenic_focus = focus,
                       .control_sites = { home, focus },
                       .circuit = std::move (cells) },
             .alignment = std::move (alignment),
             .formed_width = 3.0f * mp_units::si::metre,
             .earthwork_delta = std::vector<terrain::ElevationChange> (
               FlightFixture::count, 0.0f * terrain::surface_elevation[u::m]),
             .use = terrain::TrailUseMap (
               fixture.grid,
               std::vector<terrain::TrailInfluence> (
                 FlightFixture::count,
                 0.0f * terrain::trail_influence[mp_units::one]),
               std::vector<terrain::HomeBaseInfluence> (
                 FlightFixture::count,
                 0.0f * terrain::home_base_influence[mp_units::one])) };
  }
}

MOPPE_TEST (cinematic_flight_opens_with_a_fast_trail_reveal) {
  FlightFixture fixture;
  const terrain::TrailNetwork trail = trail_fixture (fixture);
  const position_t arrival = position (Vec3 (200, 80, 200));
  const game::CinematicFlightPlan landscape =
    game::plan_cinematic_flight (fixture.surface,
                                 fixture.flood,
                                 fixture.census,
                                 fixture.drainage,
                                 fixture.rivers,
                                 arrival);
  const game::CinematicFlightPlan plan =
    game::plan_cinematic_flight (fixture.surface,
                                 fixture.flood,
                                 fixture.census,
                                 fixture.drainage,
                                 fixture.rivers,
                                 arrival,
                                 &trail);

  MOPPE_CHECK (plan.waypoints.size () >= landscape.waypoints.size () + 3);
  MOPPE_CHECK (plan.landmarks.front ().kind ==
               game::CinematicLandmarkKind::Trail);
  MOPPE_CHECK (game::cinematic_landmark_name (
                 game::CinematicLandmarkKind::Trail) == "trail");
  const Vec3 opening_eye = position_value (plan.waypoints.front ().position);
  MOPPE_CHECK (
    opening_eye[1] >=
    terrain::surface_elevation_value (
      spatial::sample<terrain::surface_elevation> (
        fixture.surface,
        moppe::position (Vec3 (opening_eye[0], 0.0f, opening_eye[2])))) +
      104.9f);

  game::CinematicFlight flight;
  flight.start (plan, fixture.surface);
  bool looked_down_at_route = false;
  for (int frame = 0; frame < 180 && flight.active (); ++frame) {
    flight.tick (seconds (1.0f / 60.0f), fixture.surface);
    looked_down_at_route |= direction_value (flight.forward ())[1] < -0.08f;
  }
  MOPPE_CHECK (looked_down_at_route);
}

MOPPE_TEST (cinematic_flight_reads_landscape_into_distinct_places) {
  FlightFixture fixture;
  const game::CinematicFlightPlan plan =
    game::plan_cinematic_flight (fixture.surface,
                                 fixture.flood,
                                 fixture.census,
                                 fixture.drainage,
                                 fixture.rivers,
                                 position (Vec3 (200, 80, 200)));

  MOPPE_CHECK (plan.waypoints.size () >= 14);
  const auto has = [&] (game::CinematicLandmarkKind kind) {
    return std::any_of (
      plan.landmarks.begin (),
      plan.landmarks.end (),
      [kind] (const auto& landmark) { return landmark.kind == kind; });
  };
  MOPPE_CHECK (has (game::CinematicLandmarkKind::Valley));
  MOPPE_CHECK (has (game::CinematicLandmarkKind::Waterfall));
  MOPPE_CHECK (has (game::CinematicLandmarkKind::Peak));
  MOPPE_CHECK (has (game::CinematicLandmarkKind::Arrival));
  for (const game::CinematicFlightWaypoint& waypoint : plan.waypoints)
    MOPPE_CHECK (
      position_value (waypoint.position)[1] >=
      terrain::surface_elevation_value (
        spatial::sample<terrain::surface_elevation> (
          fixture.surface,
          moppe::position (Vec3 (position_value (waypoint.position)[0],
                                 0.0f,
                                 position_value (waypoint.position)[2])))) +
        8.9f);
}

MOPPE_TEST (cinematic_planner_reads_across_a_toroidal_seam) {
  constexpr int side = 17;
  constexpr std::size_t count = side * side;
  map::SurfaceGeometry surface = map::SurfaceGeometry (terrain::TerrainDomain (
    side, side, spatial_extent_in_metres (Vec3 (1600, 0, 1600))));
  for (int z = 0; z < side; ++z)
    for (int x = 0; x < side; ++x) {
      const float dx = std::min (x % side, side - x % side);
      const float dz = std::min (z % side, side - z % side);
      spatial::get<terrain::surface_elevation> (surface[terrain::TerrainIndex {
        static_cast<std::size_t> (x), static_cast<std::size_t> (z) }]) =
        moppe::terrain::surface_elevation_point ((0.2f + 0.02f * (dx + dz)) *
                                                 240.0f * mp_units::si::metre);
    }
  map::rebuild_geometry (surface);

  const terrain::TerrainDomain grid = surface.domain ();
  std::vector<terrain::CellIndex> receiver (count);
  for (std::uint32_t cell = 0; cell < count; ++cell)
    receiver[cell] = terrain::CellIndex (cell);
  const terrain::FloodField flood {
    .surface = constant_flood_surface (grid, count, 0.0f, 0.0f),
    .sea_level = terrain::surface_elevation_point (0.0f * u::m),
    .has_ocean = false,
    .ocean = std::vector<std::uint8_t> (count, 0),
    .spill_receiver = receiver
  };
  const terrain::LakeCensus census (
    std::vector<terrain::WaterBodyId> (count, terrain::LakeCensus::dry), {});
  const terrain::DrainageGraph drainage {
    .readings = constant_drainage_readings (grid, count, 0.0f, 10000.0f),
    .receiver = receiver
  };
  const terrain::RiverNetwork rivers {
    .minimum_area = 10000.0f * mp_units::si::metre * mp_units::si::metre
  };

  const game::CinematicFlightPlan plan = game::plan_cinematic_flight (
    surface, flood, census, drainage, rivers, position (Vec3 (100, 60, 100)));
  MOPPE_CHECK (!plan.empty ());
  MOPPE_CHECK (plan.landmarks.back ().kind ==
               game::CinematicLandmarkKind::Arrival);
}

MOPPE_TEST (cinematic_drone_stays_clear_and_accepts_live_trim) {
  FlightFixture fixture;
  const game::CinematicFlightPlan plan =
    game::plan_cinematic_flight (fixture.surface,
                                 fixture.flood,
                                 fixture.census,
                                 fixture.drainage,
                                 fixture.rivers,
                                 position (Vec3 (200, 80, 200)));
  game::CinematicFlight flight;
  flight.start (plan, fixture.surface);
  MOPPE_CHECK (flight.active ());
  Vec3 previous_position = position_value (flight.position ());
  Vec3 previous_forward = direction_value (flight.forward ());
  Vec3 previous_motion {};
  bool has_previous_motion = false;
  float peak_speed = speed_value (flight.speed ());

  for (int frame = 0; frame < 12000 && flight.active (); ++frame) {
    const game::CinematicFlightControls controls {
      .lateral = (frame < 180 ? 0.6f : 0.0f) * control_signal[one],
      .lift = (frame >= 180 && frame < 360 ? 0.4f : 0.0f) * control_signal[one],
      .pace = (frame < 360 ? 0.25f : 0.0f) * control_signal[one]
    };
    flight.tick (seconds (1.0f / 60.0f), fixture.surface, controls);
    const Vec3 p = position_value (flight.position ());
    const Vec3 view_forward = direction_value (flight.forward ());
    const Vec3 motion = p - previous_position;
    MOPPE_CHECK (length (motion) < 8.0f);
    if (length (motion) > 0.2f) {
      if (has_previous_motion) {
        MOPPE_CHECK (dot (normalized (motion), normalized (previous_motion)) >
                     0.90f);
      }
      previous_motion = motion;
      has_previous_motion = true;
    }
    previous_position = p;
    MOPPE_CHECK (dot (view_forward, previous_forward) > 0.995f);
    previous_forward = view_forward;
    peak_speed = std::max (peak_speed, speed_value (flight.speed ()));
    MOPPE_CHECK (std::abs (radians_value (flight.bank ())) <= 0.301f);
    MOPPE_CHECK (
      p[1] >= terrain::surface_elevation_value (
                spatial::sample<terrain::surface_elevation> (
                  fixture.surface, moppe::position (Vec3 (p[0], 0.0f, p[2])))) +
                17.9f);
    MOPPE_CHECK (std::isfinite (direction_value (flight.forward ())[0]));
    MOPPE_CHECK (flight.motion_blur () >= 0.08f * proportion[one]);
    MOPPE_CHECK (flight.motion_blur () <= 0.72f * proportion[one]);
  }
  MOPPE_CHECK (seconds_value (flight.elapsed ()) > 1.0f);
  MOPPE_CHECK (peak_speed > 150.0f);
  MOPPE_CHECK (!flight.active ());
}

MOPPE_TEST (cinematic_flight_clears_forest_canopy_and_visits_sanctuary) {
  FlightFixture fixture;
  std::vector<game::RiverFlightTree> trees;
  for (int z = 0; z < FlightFixture::side; ++z)
    for (int x = 0; x < FlightFixture::side; ++x)
      trees.push_back ({ .at = plan_position (
                           static_cast<float> (x) *
                             meters_value (fixture.grid.spacing_x ()) * u::m,
                           static_cast<float> (z) *
                             meters_value (fixture.grid.spacing_z ()) * u::m),
                         .height = 42.0f * u::m });
  const std::vector<position_t> sanctuaries = { position (
    Vec3 (400.0f, 190.0f, 1200.0f)) };
  const game::CinematicFlightPlan plan =
    game::plan_cinematic_flight (fixture.surface,
                                 fixture.flood,
                                 fixture.census,
                                 fixture.drainage,
                                 fixture.rivers,
                                 position (Vec3 (200, 80, 200)),
                                 nullptr,
                                 trees,
                                 35.0f * u::s,
                                 sanctuaries);
  MOPPE_CHECK (!plan.empty ());
  MOPPE_CHECK (std::any_of (
    plan.landmarks.begin (), plan.landmarks.end (), [] (const auto& lm) {
      return lm.kind == game::CinematicLandmarkKind::Sanctuary;
    }));
  MOPPE_CHECK (game::cinematic_landmark_name (
                 game::CinematicLandmarkKind::Sanctuary) == "sanctuary");

  game::CinematicFlight flight;
  flight.start (plan, fixture.surface);
  int frames = 0;
  for (; frames < 6000 && flight.active (); ++frames) {
    flight.tick (seconds (1.0f / 60.0f), fixture.surface);
    const position_t p = flight.position ();
    const terrain::SurfaceElevation ground =
      spatial::sample<terrain::surface_elevation> (
        fixture.surface, at_height (moppe::plan (p), 0.0f * u::m));
    const meters_t eye_y = position_value (p)[1] * u::m;
    MOPPE_CHECK (eye_y >= terrain::surface_elevation_value (ground) * u::m +
                            4.0f * u::m);
    // Must never punch into any tree crown: either clear horizontally or above
    // the 42 m crown top.
    for (const game::RiverFlightTree& tree : trees) {
      const meters_t dx = terrain::minimum_image_delta (
        x_of (moppe::plan (p)) - x_of (tree.at), fixture.grid.period_x ());
      const meters_t dz = terrain::minimum_image_delta (
        z_of (moppe::plan (p)) - z_of (tree.at), fixture.grid.period_z ());
      if (dx * dx + dz * dz < 6.0f * u::m * 6.0f * u::m) {
        const terrain::SurfaceElevation tg =
          spatial::sample<terrain::surface_elevation> (
            fixture.surface, at_height (tree.at, 0.0f * u::m));
        MOPPE_CHECK (eye_y >= terrain::surface_elevation_value (tg) * u::m +
                                tree.height);
      }
    }
  }
  MOPPE_CHECK (!flight.active ());
  MOPPE_CHECK (frames > 60);
}

MOPPE_TEST (cinematic_flight_guards_nan_step_controls_and_zero_anticipation) {
  FlightFixture fixture;
  game::CinematicFlightPlan plan;
  plan.style.anticipation = 0.0f * u::m;
  plan.style.subject_smoothing = 0.0f * u::m;
  plan.waypoints.push_back ({ .position = position (Vec3 (100, 180, 100)),
                              .subject = position (Vec3 (100, 120, 300)),
                              .cruise_speed = 40.0f * u::m / u::s,
                              .field_of_view = 60.0f * u::deg });
  plan.waypoints.push_back ({ .position = position (Vec3 (100, 180, 500)),
                              .subject = position (Vec3 (100, 120, 100)),
                              .cruise_speed = 40.0f * u::m / u::s,
                              .field_of_view = 60.0f * u::deg });

  game::CinematicFlight flight;
  flight.start (plan, fixture.surface);
  MOPPE_CHECK (flight.active ());

  const control_signal_t nan_ctl =
    std::numeric_limits<float>::quiet_NaN () * control_signal[one];
  const game::CinematicFlightControls bad { .lateral = nan_ctl,
                                            .lift = nan_ctl,
                                            .pace = nan_ctl };
  flight.tick (
    seconds (std::numeric_limits<float>::quiet_NaN ()), fixture.surface, bad);
  flight.tick (seconds (-0.5f), fixture.surface, bad);
  flight.tick (seconds (1.0f / 60.0f), fixture.surface, bad);

  const position_t pos = flight.position ();
  const direction_t fwd = flight.forward ();
  MOPPE_CHECK (std::isfinite (position_value (pos)[0]) &&
               std::isfinite (position_value (pos)[1]) &&
               std::isfinite (position_value (pos)[2]));
  MOPPE_CHECK (std::isfinite (direction_value (fwd)[0]) &&
               std::isfinite (direction_value (fwd)[1]) &&
               std::isfinite (direction_value (fwd)[2]));
  MOPPE_CHECK_NEAR (length (direction_value (fwd)), 1.0f, 1e-4f);
  const Mat4 view = flight.view_matrix ();
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c)
      MOPPE_CHECK (std::isfinite (view.at (r, c)));
}
