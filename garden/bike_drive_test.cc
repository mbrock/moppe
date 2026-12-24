#include "survey.hh"
#include "survey_fleet.hh"

#include <tests/test.hh>

namespace moppe::garden {
  MOPPE_TEST (bike_climbs_a_finite_survey_then_brakes_and_reverses) {
    Survey site;
    Grid hill { plan_position (-38, 100), 1.f * u::m, 17, 65, {} };
    for (int z = 0; z < hill.height; ++z)
      for (int x = 0; x < hill.width; ++x)
        hill.samples.push_back (25.f + .08f * z);
    site.ground.push_back (std::move (hill));
    mov::TrunkField field;
    SurveyFleet fleet (site,
                       field,
                       { site.on_ground (plan_position (-24, 105)) },
                       { site.on_ground (plan_position (-30, 105)) });
    fleet.mount (Ride::bike);
    const auto& bike = fleet.bike ();
    const auto speed = [&] {
      return quantity_cast<isq::speed> (
        dot (bike.velocity (), bike.forward ()));
    };
    constexpr auto full = 1.f * control_signal[one];
    fleet.advance (3.f * u::s, { .drive = full });
    const auto at =
      bike.point (displacement ({}, -mov::RigidBike::ride_height, {}));
    MOPPE_CHECK (z_of (at) > 115.f * u::m);
    MOPPE_CHECK_NEAR (meters_value (x_of (at)), -30.f, .5f);
    MOPPE_CHECK (speed () > 5.f * u::m / u::s);
    MOPPE_CHECK (direction_value (bike.forward ())[1] > .04f);
    MOPPE_CHECK_NEAR (
      meters_value (y_of (at)), meters_value (site.level (plan (at))), .08f);
    // Holding back brakes first, then walks the bike backwards.
    for (int i = 0; i < 180 && speed () > speed_t {}; ++i)
      fleet.advance (1.f * u::s / 60, { .drive = -full });
    MOPPE_CHECK (abs (speed ()) < .25f * u::m / u::s);
    fleet.advance (1.f * u::s, { .drive = -full });
    MOPPE_CHECK (speed () < -.5f * u::m / u::s);
  }

  MOPPE_TEST (bike_turns_and_banks_right_on_a_survey) {
    Survey site;
    site.ground.push_back ({ plan_position (-20, -5),
                             1.f * u::m,
                             41,
                             41,
                             std::vector<float> (41 * 41) });
    mov::TrunkField field;
    SurveyFleet fleet (site, field, { position (Vec3 (7, 0, 0)) }, {});
    fleet.mount (Ride::bike);
    const auto& bike = fleet.bike ();
    constexpr auto gas = .6f * control_signal[one];
    fleet.advance (1.f * u::s, { .drive = gas });
    fleet.advance (1.f * u::s,
                   { .turn = .5f * control_signal[one], .drive = gas });
    const auto forward = direction_value (bike.forward ());
    MOPPE_CHECK (forward[0] < -.2f);
    MOPPE_CHECK (bike.fork_angle () > .03f * u::rad);
    const auto right = cross (forward, Vec3 (0, 1, 0));
    MOPPE_CHECK (dot (direction_value (bike.up ()), right) > .05f);
  }

  MOPPE_TEST (bike_stops_against_a_survey_wall) {
    Survey site;
    site.ground.push_back ({ plan_position (-10, -10),
                             1.f * u::m,
                             21,
                             21,
                             std::vector<float> (21 * 21) });
    mov::TrunkField field;
    const mov::SolidBox wall { .center = position (Vec3 (0, 1, 5)),
                               .half_extents =
                                 spatial_extent_in_metres (Vec3 (5, 1, .1f)) };
    field.append_boxes ({ &wall, 1 });
    SurveyFleet fleet (site, field, { position (Vec3 (7, 0, 0)) }, {});
    fleet.mount (Ride::bike);
    fleet.advance (3.f * u::s, { .drive = .3f * control_signal[one] });
    MOPPE_CHECK (z_of (fleet.bike ().position ()) > 3.f * u::m);
    MOPPE_CHECK (z_of (fleet.bike ().position ()) < 4.6f * u::m);
  }

  MOPPE_TEST (remounting_keeps_the_boosted_bike_in_flight) {
    Survey site;
    site.ground.push_back ({ plan_position (-10, -10),
                             1.f * u::m,
                             21,
                             21,
                             std::vector<float> (21 * 21) });
    mov::TrunkField field;
    SurveyFleet fleet (site, field, { position (Vec3 (7, 0, 0)) }, {});
    fleet.mount (Ride::bike);
    const auto start = fleet.bike ().position ();
    fleet.advance (.5f * u::s, { .boost = 1.f * proportion[one] });
    const auto height = y_of (fleet.bike ().position ());
    const auto charge = fleet.bike ().boost_charge ();
    MOPPE_CHECK (height > y_of (start) + .5f * u::m);
    MOPPE_CHECK (charge < 1.f * proportion[one]);
    fleet.mount ({});
    fleet.mount (Ride::bike);
    MOPPE_CHECK (y_of (fleet.bike ().position ()) == height);
    MOPPE_CHECK (fleet.bike ().boost_charge () == charge);
    fleet.advance (.1f * u::s, {});
    MOPPE_CHECK (y_of (fleet.bike ().position ()) > height);
  }
}
