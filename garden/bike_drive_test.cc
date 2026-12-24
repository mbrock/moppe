#include "bike_drive.hh"
#include "survey.hh"

#include <tests/test.hh>

namespace moppe::garden {
  MOPPE_TEST (bike_climbs_a_finite_survey_and_brakes_without_reversing) {
    Survey site;
    Grid hill { plan_position (-38, 100), 1.f * u::m, 17, 65, {} };
    for (int z = 0; z < hill.height; ++z)
      for (int x = 0; x < hill.width; ++x)
        hill.samples.push_back (25.f + .08f * z);
    site.ground.push_back (std::move (hill));
    mov::TrunkField field;
    BikeDrive bike (site, field, { site.on_ground (plan_position (-30, 105)) });
    constexpr auto full = 1.f * control_signal[one];
    bike.advance (3.f * u::s, full, {}, false);
    const auto frame = bike.ground ();
    MOPPE_CHECK (z_of (frame.at) > 115.f * u::m);
    MOPPE_CHECK_NEAR (meters_value (x_of (frame.at)), -30.f, .5f);
    MOPPE_CHECK (bike.speed () > 5.f * u::m / u::s);
    MOPPE_CHECK (direction_value (frame.forward)[1] > .04f);
    MOPPE_CHECK_NEAR (meters_value (y_of (frame.at)),
                      meters_value (site.level (plan (frame.at))),
                      .08f);
    bike.advance (3.f * u::s, full, {}, true);
    MOPPE_CHECK (abs (bike.speed ()) < .25f * u::m / u::s);
    bike.advance (1.f * u::s, -full, {}, false);
    MOPPE_CHECK (bike.speed () < -.5f * u::m / u::s);
  }

  MOPPE_TEST (bike_turns_and_banks_right_on_a_survey) {
    Survey site;
    site.ground.push_back ({ plan_position (-20, -5),
                             1.f * u::m,
                             41,
                             41,
                             std::vector<float> (41 * 41) });
    mov::TrunkField field;
    BikeDrive bike (site, field, {});
    constexpr auto gas = .6f * control_signal[one];
    bike.advance (1.f * u::s, gas, {}, false);
    bike.advance (1.f * u::s, gas, .5f * control_signal[one], false);
    const auto forward = direction_value (bike.ground ().forward);
    MOPPE_CHECK (forward[0] < -.2f);
    MOPPE_CHECK (bike.steer () > .03f * u::rad);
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
    BikeDrive bike (site, field, {});
    bike.advance (3.f * u::s, .3f * control_signal[one], {}, false);
    MOPPE_CHECK (z_of (bike.ground ().at) > 3.f * u::m);
    MOPPE_CHECK (z_of (bike.ground ().at) < 4.6f * u::m);
  }
}
