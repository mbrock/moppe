#include "survey.hh"
#include "survey_fleet.hh"

#include <tests/test.hh>

namespace moppe::garden {
  MOPPE_TEST (estate_climbs_a_finite_survey_then_brakes_and_reverses) {
    // The patch extends past the sides and must recentre during the climb.
    Survey site;
    Grid hill { plan_position (-38, 100), 1.f * u::m, 17, 65, {} };
    for (int z = 0; z < hill.height; ++z)
      for (int x = 0; x < hill.width; ++x)
        hill.samples.push_back (25.f + .1f * z);
    site.ground.push_back (std::move (hill));
    mov::TrunkField field;
    SurveyFleet fleet (site,
                       field,
                       { site.on_ground (plan_position (-30, 105)) },
                       { site.on_ground (plan_position (-24, 105)) });
    fleet.mount (Ride::car);
    const auto& car = fleet.car ();
    const auto speed = [&] {
      return quantity_cast<isq::speed> (dot (car.velocity (), car.forward ()));
    };
    constexpr auto full = 1.f * control_signal[one];
    fleet.advance (3.f * u::s, { .drive = full });
    const auto at =
      car.point (displacement ({}, -estate_rig ().wheel_radius, {}));
    MOPPE_CHECK (z_of (at) > 115.f * u::m);
    MOPPE_CHECK (speed () > 5.f * u::m / u::s);
    MOPPE_CHECK (direction_value (car.forward ())[1] > .06f);
    MOPPE_CHECK (direction_value (car.up ())[2] < -.06f);
    MOPPE_CHECK_NEAR (
      meters_value (y_of (at)), meters_value (site.level (plan (at))), .05f);
    fleet.advance (2.f * u::s, { .boost = 1.f * proportion[one] });
    MOPPE_CHECK (abs (speed ()) < .3f * u::m / u::s);
    fleet.advance (1.f * u::s, { .turn = full, .drive = -full });
    MOPPE_CHECK (speed () < -1.f * u::m / u::s);
    MOPPE_CHECK (car.steer () > .1f * u::rad);
  }

  MOPPE_TEST (estate_stops_against_a_survey_wall) {
    Survey site;
    site.ground.push_back ({ plan_position (-10, -10),
                             1.f * u::m,
                             21,
                             21,
                             std::vector<float> (21 * 21) });
    mov::TrunkField field;
    SurveyFleet fleet (site, field, {}, { position (Vec3 (7, 0, 0)) });
    const mov::SolidBox wall { .center = position (Vec3 (0, 1, 7)),
                               .half_extents =
                                 spatial_extent_in_metres (Vec3 (5, 1, .1f)) };
    field.append_boxes ({ &wall, 1 });
    fleet.mount (Ride::car);
    fleet.advance (3.f * u::s, { .drive = 1.f * control_signal[one] });
    MOPPE_CHECK_NEAR (
      meters_value (z_of (fleet.car ().position ())), 4.45f, .2f);
  }

  MOPPE_TEST (bike_meets_the_parked_estate_on_the_same_survey) {
    Survey site;
    site.ground.push_back ({ plan_position (-10, -10),
                             1.f * u::m,
                             21,
                             21,
                             std::vector<float> (21 * 21) });
    mov::TrunkField field;
    SurveyFleet fleet (site, field, { position (Vec3 (0, 0, 7)) }, {});
    fleet.mount (Ride::bike);
    fleet.advance (3.f * u::s, { .drive = .3f * control_signal[one] });
    const auto bike_z = z_of (fleet.bike ().position ());
    MOPPE_CHECK (bike_z > 2.f * u::m);
    MOPPE_CHECK (z_of (fleet.car ().position ()) - bike_z > 3.f * u::m);
  }
}
