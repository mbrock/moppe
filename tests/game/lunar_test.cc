#include <tests/test.hh>

#include <moppe/game/lunar_realm.hh>
#include <moppe/mov/character.hh>
#include <moppe/mov/helicopter.hh>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
  using namespace moppe;
  using namespace moppe::game;

  MOPPE_TEST (lunar_realm_cratered_surface_and_tranquility_base) {
    const LunarRealm moon;

    MOPPE_CHECK (moon.craters ().size () >= 80u);
    MOPPE_CHECK (moon.boulders ().size () >= 80u);

    const position_t pad = moon.landing_pad ();
    const meters_t pad_y = y_of (pad);
    MOPPE_CHECK_NEAR (meters_value (pad_y),
                      meters_value (LunarRealm::base_elevation),
                      6.0f);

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
    shuttle.place_in_flight (
      position (Vec3 (220.0f, 400.0f, 220.0f)),
      unit_direction (Vec3 (0.0f, 0.0f, 1.0f)),
      velocity (Vec3 (0.0f, -5.0f, 40.0f)));
    for (int i = 0; i < 15; ++i)
      shuttle.update ((1.0f / 60.0f) * u::s, 0.0f * u::m);
    MOPPE_CHECK_NEAR (meters_value (y_of (shuttle.position ())), 400.0f, 40.0f);
  }
}
