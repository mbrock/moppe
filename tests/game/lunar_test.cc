#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <moppe/game/game_session.hh>
#include <moppe/game/lunar_realm.hh>
#include <moppe/mov/character.hh>
#include <moppe/mov/helicopter.hh>
#include <moppe/mov/pogo.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
  using namespace moppe;
  using namespace moppe::game;

  MOPPE_TEST (shuttle_prepares_indexed_moon_chunks_one_upload_at_a_time) {
    struct Survey : test::RecordingRenderer {
      std::size_t points = 0, corners = 0;
      render::MeshPtr
      create_indexed_mesh (const render::IndexedMesh& mesh) override {
        points += mesh.vertices.size ();
        corners += mesh.indices.size ();
        MOPPE_CHECK (mesh.runs.size () == 1);
        MOPPE_CHECK (mesh.runs[0].count == mesh.indices.size ());
        for (auto index : mesh.indices)
          MOPPE_CHECK (index < mesh.vertices.size ());
        return RecordingRenderer::create_indexed_mesh (mesh);
      }
    };
    Survey renderer;
    LunarRealm moon;
    for (int i = 0; i < 100; ++i) {
      const auto count = renderer.baked_vertex_counts.size ();
      moon.prepare_meshes (renderer, nullptr);
      MOPPE_CHECK (renderer.baked_vertex_counts.size () <= count + 1);
    }
    const auto cells = LunarRealm::grid_resolution - 1;
    MOPPE_CHECK (renderer.corners == 6 * cells * cells);
    MOPPE_CHECK (renderer.points < 2 * cells * cells);
    const auto baked = renderer.baked_vertex_counts;
    moon.ensure_meshes (renderer, nullptr);
    MOPPE_CHECK (renderer.baked_vertex_counts == baked);

    // Cancel partway through and start from the surface. The instant
    // path must produce the same complete set of draws.
    moon.clear_gpu ();
    for (int i = 0; i < 8; ++i)
      moon.prepare_meshes (renderer, nullptr);
    moon.clear_gpu ();
    Survey direct;
    moon.ensure_meshes (direct, nullptr);
    MOPPE_CHECK (direct.baked_vertex_counts == baked);
  }

  MOPPE_TEST (lunar_realm_cratered_surface_and_tranquility_base) {
    const LunarRealm moon;

    MOPPE_CHECK (moon.craters ().size () >= 80u);
    MOPPE_CHECK (moon.boulders ().size () >= 80u);

    const position_t pad = moon.landing_pad ();
    const meters_t pad_y = y_of (pad);
    MOPPE_CHECK_NEAR (
      meters_value (pad_y), meters_value (LunarRealm::base_elevation), 6.0f);

    // Landing pad apron should be gentle enough for safe touchdown.
    const direction_t pad_n = moon.normal_at (plan (pad));
    MOPPE_CHECK (direction_value (pad_n)[1] > 0.96f);

    // Highland perimeter rises cleanly above the flat mare basin.
    const plan_position_t rim_pt =
      plan (pad) + plan_displacement (980.0f * u::m, 0.0f * u::m);
    MOPPE_CHECK (moon.elevation_at (rim_pt) > pad_y + 15.0f * u::m);

    // Key Tranquility Base landmarks sit grounded on the lunar regolith.
    for (const position_t& p : { moon.flag_position (),
                                 moon.plaque_position (),
                                 moon.lm_position (),
                                 moon.lrv_position (),
                                 moon.alsep_position () }) {
      MOPPE_CHECK_NEAR (meters_value (y_of (p)),
                        meters_value (moon.elevation_at (plan (p))),
                        0.05f);
    }

    // Approach pose hovers well above the landing pad.
    const position_t approach = moon.approach_position ();
    const meters_t approach_agl =
      y_of (approach) - moon.elevation_at (plan (approach));
    MOPPE_CHECK (approach_agl > 60.0f * u::m);

    // Tranquility Base monuments and boulders populate TrunkField colliders.
    const auto nearby = moon.trunks ().gather (pad, 60.0f * u::m);
    MOPPE_CHECK (nearby.size () >= 5u);
  }

  MOPPE_TEST (lunar_gravity_gives_higher_longer_jumps) {
    const LunarRealm moon;
    const position_t pad = moon.landing_pad ();

    const auto measure_jump = [&] (scale_factor_t gravity_scale) {
      mov::Character body;
      body.spawn (pad);
      constexpr seconds_t dt = (1.0f / 60.0f) * u::s;
      meters_t peak = y_of (pad);
      seconds_t air {};
      for (int i = 0; i < 360; ++i) {
        mov::CharacterIntent intent {};
        intent.jump = (i == 2);
        body.step (dt, intent, moon.surface (), nullptr, gravity_scale);
        peak = std::max (peak, y_of (body.position ()));
        if (!body.grounded ())
          air += dt;
        if (i > 10 && body.grounded ())
          break;
      }
      return std::pair { peak - y_of (pad), air };
    };

    const auto [earth_h, earth_air] = measure_jump (1.0f * scale_factor[one]);
    const auto [lunar_h, lunar_air] =
      measure_jump (LunarRealm::lunar_gravity_scale);

    MOPPE_CHECK (lunar_h > earth_h * 2.5f);
    MOPPE_CHECK (lunar_air > earth_air * 2.0f);
  }

  MOPPE_TEST (nasa_shuttle_rebinds_to_lunar_surface_and_returns) {
    map::SurfaceGeometry earth (
      terrain::TerrainDomain (32, 32, 20.0f * u::m, 20.0f * u::m));
    auto& elev = spatial::get<terrain::surface_elevation> (earth);
    for (auto& e : elev)
      e = terrain::surface_elevation_point (10.0f * u::m);

    LunarRealm moon;
    mov::Helicopter shuttle (earth, mov::FlightProfile::nasa_shuttle);
    shuttle.place (position (Vec3 (200.0f, 10.0f, 200.0f)),
                   unit_direction (Vec3 (0.0f, 0.0f, 1.0f)));
    MOPPE_CHECK_NEAR (meters_value (y_of (shuttle.position ())), 10.0f, 1.0f);

    // Trans-Lunar Injection: rebind to Moon surface at 1/6g in flight.
    shuttle.set_surface (moon.surface ());
    shuttle.set_trunks (&moon.trunks ());
    shuttle.set_gravity_scale (LunarRealm::lunar_gravity_scale);
    MOPPE_CHECK_NEAR (shuttle.gravity_scale ().numerical_value_in (one),
                      LunarRealm::lunar_gravity_scale.numerical_value_in (one),
                      1e-4f);

    const position_t approach = moon.approach_position ();
    shuttle.place_in_flight (
      approach, moon.landing_heading (), velocity (Vec3 (0.0f, -3.0f, 20.0f)));
    MOPPE_CHECK (!shuttle.grounded ());
    MOPPE_CHECK (shuttle.altitude () > 60.0f * u::m);

    for (int i = 0; i < 30; ++i)
      shuttle.update ((1.0f / 60.0f) * u::s, -1e6f * u::m);
    MOPPE_CHECK (std::isfinite (meters_value (y_of (shuttle.position ()))));
    MOPPE_CHECK (y_of (shuttle.position ()) > 4000.0f * u::m);

    // Land directly on Mare Tranquillitatis landing pad.
    shuttle.place (moon.landing_pad (), moon.landing_heading ());
    MOPPE_CHECK (shuttle.grounded ());
    MOPPE_CHECK_NEAR (meters_value (y_of (shuttle.position ())),
                      meters_value (y_of (moon.landing_pad ())),
                      1.0f);

    // Trans-Earth Injection: rebind cleanly back to Earth at 1.0g.
    shuttle.set_surface (earth);
    shuttle.set_trunks (nullptr);
    shuttle.set_gravity_scale (1.0f * scale_factor[one]);
    shuttle.place_in_flight (position (Vec3 (220.0f, 400.0f, 220.0f)),
                             unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
                             velocity (Vec3 (0.0f, -5.0f, 40.0f)));
    for (int i = 0; i < 15; ++i)
      shuttle.update ((1.0f / 60.0f) * u::s, 0.0f * u::m);
    MOPPE_CHECK_NEAR (meters_value (y_of (shuttle.position ())), 400.0f, 40.0f);
  }

  MOPPE_TEST (nasa_shuttle_parachute_soft_landing_and_runway_drag_chute) {
    map::SurfaceGeometry earth (
      terrain::TerrainDomain (64, 64, 15.0f * u::m, 15.0f * u::m));
    auto& elev = spatial::get<terrain::surface_elevation> (earth);
    for (auto& e : elev)
      e = terrain::surface_elevation_point (10.0f * u::m);

    // 1) Airborne parachute descent lands gently from 36 m AGL without
    // holding Shift or Space.
    mov::Helicopter orbiter (earth, mov::FlightProfile::nasa_shuttle);
    orbiter.place_in_flight (position (Vec3 (400.0f, 46.0f, 400.0f)),
                             unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
                             velocity (Vec3 (0.0f, -14.0f, 35.0f)));
    orbiter.set_parachute (1.0f * proportion[one]);
    constexpr seconds_t dt = (1.0f / 60.0f) * u::s;
    for (int i = 0; i < 600; ++i) {
      orbiter.update (dt, -100.0f * u::m);
      if (orbiter.grounded ())
        break;
    }
    MOPPE_CHECK (orbiter.altitude () < 2.0f * u::m);
    const speed_t landing_vy =
      std::fabs (velocity_value (orbiter.velocity ())[1]) * u::m / u::s;
    MOPPE_CHECK (landing_vy < 6.0f * u::m / u::s);

    // 2) Runway drag chute brakes fast touchdown speed much faster than
    // rolling cleanly with no chute.
    const auto rollout_speed = [&] (proportion_t chute) {
      mov::Helicopter s (earth, mov::FlightProfile::nasa_shuttle);
      s.place_in_flight (position (Vec3 (400.0f, 10.2f, 400.0f)),
                         unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
                         velocity (Vec3 (0.0f, 0.0f, 48.0f)));
      s.set_parachute (chute);
      for (int i = 0; i < 120; ++i)
        s.update (dt, -100.0f * u::m);
      return length (velocity_value (s.velocity ())) * u::m / u::s;
    };
    const speed_t no_chute = rollout_speed (0.0f * proportion[one]);
    const speed_t with_chute = rollout_speed (1.0f * proportion[one]);
    MOPPE_CHECK (with_chute < no_chute * 0.55f);
  }

  MOPPE_TEST (lunar_pogo_stick_mounts_and_bounces_high_in_low_gravity) {
    const LunarRealm moon;
    const position_t pad = moon.landing_pad ();

    // 1) Pogo stick bounces dramatically higher and longer at 1/6g than 1g.
    const auto measure_pogo_bounce = [&] (scale_factor_t gravity_scale) {
      mov::Pogo pogo;
      pogo.spawn (pad, moon.landing_heading ());
      pogo.set_pump (true);
      constexpr seconds_t dt = (1.0f / 60.0f) * u::s;
      meters_t peak = y_of (pad);
      seconds_t air {};
      bool launched = false;
      for (int i = 0; i < 900; ++i) {
        pogo.update (dt, moon.surface (), nullptr, gravity_scale);
        peak = std::max (peak, y_of (pogo.position ()));
        if (pogo.just_bounced ())
          launched = true;
        if (launched && !pogo.grounded ())
          air += dt;
        if (launched && pogo.just_landed ())
          break;
      }
      return std::pair { peak - y_of (pad), air };
    };

    const auto [earth_h, earth_air] =
      measure_pogo_bounce (1.0f * scale_factor[one]);
    const auto [lunar_h, lunar_air] =
      measure_pogo_bounce (LunarRealm::lunar_gravity_scale);

    MOPPE_CHECK (lunar_h > earth_h * 4.0f);
    MOPPE_CHECK (lunar_air > earth_air * 3.5f);

    // 2) GameSession allows mounting and dismounting the pogo stick on the
    // Moon.
    WorldParams wp;
    wp.map_size = spatial_extent_in_metres (Vec3 (2400.0f, 500.0f, 2400.0f));
    GameSession session (wp, moon.surface ());
    session.logic ().m_on_moon = true;
    session.walker ().spawn (pad, moon.landing_heading ());
    session.set_mode (Doing::on_foot ());
    MOPPE_CHECK (session.can_mount_pogo ());

    mount_pogo (session);
    MOPPE_CHECK (session.logic ().m_doing == Doing::pogoing ());
    dismount_pogo (session);
    MOPPE_CHECK (session.logic ().m_doing == Doing::on_foot ());
  }
}
