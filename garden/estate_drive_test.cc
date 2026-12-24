#include "estate_drive.hh"
#include "survey.hh"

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
    EstateDrive car (
      site, field, { site.on_ground (plan_position (-30, 105)) });
    constexpr auto full = 1.f * control_signal[one];
    car.advance (3.f * u::s, full, {}, false);
    auto frame = car.ground ();
    MOPPE_CHECK (z_of (frame.at) > 115.f * u::m);
    MOPPE_CHECK (car.speed () > 5.f * u::m / u::s);
    MOPPE_CHECK (direction_value (frame.forward)[1] > .06f);
    MOPPE_CHECK (direction_value (car.up ())[2] < -.06f);
    MOPPE_CHECK_NEAR (meters_value (y_of (frame.at)),
                      meters_value (site.level (plan (frame.at))),
                      .05f);
    car.advance (2.f * u::s, {}, {}, true);
    MOPPE_CHECK (abs (car.speed ()) < .3f * u::m / u::s);
    car.advance (1.f * u::s, -full, full, false);
    MOPPE_CHECK (car.speed () < -1.f * u::m / u::s);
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
    EstateDrive car (site, field, {});
    const mov::SolidBox wall { .center = position (Vec3 (0, 1, 7)),
                               .half_extents =
                                 spatial_extent_in_metres (Vec3 (5, 1, .1f)) };
    field.append_boxes ({ &wall, 1 });
    car.advance (3.f * u::s, 1.f * control_signal[one], {}, false);
    MOPPE_CHECK_NEAR (meters_value (z_of (car.ground ().at)), 4.45f, .2f);
  }
}
