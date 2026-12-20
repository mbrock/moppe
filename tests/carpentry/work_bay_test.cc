#include <moppe/carpentry/work_bay.hh>

#include <tests/test.hh>

#include <limits>

namespace moppe::carpentry {
  namespace {
    Sounding ledge_slope (meters_t station, meters_t x) {
      const auto h = .32f * u::m + .04f * x - .05f * station;
      return { h, h + .01f * u::m };
    }
  }

  MOPPE_TEST (workshop_faces_the_foot_traffic_and_fits_the_bank) {
    for (int side : { -1, 1 }) {
      const auto bay = fit_work_bay (ledge_slope, side * 2.f * u::m);
      MOPPE_CHECK (bay.has_value ());
      MOPPE_CHECK (bay->bents.size () == 4);
      MOPPE_CHECK (bay->back () == -10.5f * u::m);
      MOPPE_CHECK (bay->bench.x * side < meters_t {});
      for (const auto& bent : bay->bents) {
        MOPPE_CHECK (bent.ground[0] != bent.ground[1]);
        MOPPE_CHECK (bent.ground[0] ==
                     ledge_slope (bent.station, -2.5f * u::m).surface);
        MOPPE_CHECK (bay->tie >= bent.ground[1] + 2.85f * u::m);
      }
      const auto& b = bay->bench;
      for (int i = 0; i < 4; ++i)
        MOPPE_CHECK (b.feet[i] ==
                     ledge_slope (b.station (i), b.offset (i)).surface);
    }
  }

  MOPPE_TEST (the_roof_stops_at_wet_ground_or_a_break_in_the_hill) {
    MOPPE_CHECK (!fit_work_bay ({}, {}));
    for (auto limit : { -9.f * u::m, -6.f * u::m }) {
      const auto bay = fit_work_bay (
        [=] (meters_t z, meters_t x) {
          if (z == limit && x == meters_t {})
            return Sounding {};
          return ledge_slope (z, x);
        },
        {});
      if (limit == -9.f * u::m) {
        MOPPE_CHECK (bay.has_value ());
        MOPPE_CHECK (bay->back () == -8.f * u::m);
      } else {
        MOPPE_CHECK (!bay);
      }
    }
    MOPPE_CHECK (!fit_work_bay (
      [] (meters_t, meters_t) {
        return Sounding { .3f * u::m,
                          std::numeric_limits<float>::quiet_NaN () * u::m };
      },
      {}));
  }

  MOPPE_TEST (the_bench_can_change_sides_for_level_footing) {
    const auto bay = fit_work_bay (
      [] (meters_t z, meters_t x) {
        auto h = ledge_slope (z, x);
        if (x > 1.f * u::m && z > -4.f * u::m)
          h.floor += .2f * u::m;
        return h;
      },
      -1.f * u::m);
    MOPPE_CHECK (bay.has_value ());
    MOPPE_CHECK (bay->bench.x < meters_t {});
  }
}
