#include <moppe/carpentry/brygga.hh>

#include <tests/test.hh>

#include <cmath>
#include <limits>

namespace moppe::carpentry {
  namespace {
    Sounding cross_slope (meters_t station, meters_t offset) {
      // The visible hill is steeper than the interpolated ground.
      const auto bank = .365f * u::m - station * .17f;
      return { bank + offset * .06f, bank - .01f * u::m };
    }
  }

  MOPPE_TEST (the_bank_sets_the_deck_and_each_foot_meets_its_own_bed) {
    const auto pier =
      fit_brygga (20.f * u::m, .78f * u::m, .9f * proportion[one], cross_slope);
    MOPPE_CHECK (pier.has_value ());
    MOPPE_CHECK_NEAR (meters_value (pier->deck), .6038f, .0001f);
    MOPPE_CHECK_NEAR (meters_value (pier->step), .2488f, .0001f);
    MOPPE_CHECK (pier->floor_length () == pier->length);
    MOPPE_CHECK (pier->feet.size () == 20);
    MOPPE_CHECK (pier->feet[0].packing > pier->feet[1].packing);
    MOPPE_CHECK (pier->feet.front ().kind == Bearing::Kind::stone);
    MOPPE_CHECK (pier->feet.back ().kind == Bearing::Kind::pile);
    for (const auto& foot : pier->feet) {
      MOPPE_CHECK (foot.bottom < foot.ground);
      MOPPE_CHECK (foot.ground ==
                   cross_slope (foot.station, foot.offset).surface);
      MOPPE_CHECK (foot.ground + foot.packing < pier->underside ());
      MOPPE_CHECK (foot.drift == meters_t {});
    }
  }

  MOPPE_TEST (weather_takes_a_board_but_does_not_move_the_bank) {
    const auto pier =
      fit_brygga (20.f * u::m, .78f * u::m, .1f * proportion[one], cross_slope);
    MOPPE_CHECK (pier.has_value ());
    MOPPE_CHECK_NEAR (meters_value (pier->deck), .6038f, .0001f);
    MOPPE_CHECK (pier->missing_end ());
    MOPPE_CHECK (pier->floor_length () == pier->length - pier->pitch ());
    MOPPE_CHECK (pier->feet.back ().drift > meters_t {});
    MOPPE_CHECK (pier->feet.front ().drift == meters_t {});
    MOPPE_CHECK (pier->feet.back ().station < pier->floor_length ());
  }

  MOPPE_TEST (a_buried_pier_or_a_cliff_is_not_a_landing) {
    const auto build = [] (const Soundings& bed) {
      return fit_brygga (10.f * u::m, .78f * u::m, .5f * proportion[one], bed);
    };
    MOPPE_CHECK (!build ({}));
    MOPPE_CHECK (!build ([] (meters_t, meters_t) { return Sounding {}; }));
    MOPPE_CHECK (!build ([] (meters_t s, meters_t x) {
      auto h = cross_slope (s, x);
      if (s > 3.f * u::m && s < 3.5f * u::m)
        h.floor = 1.f * u::m;
      return h;
    }));
    MOPPE_CHECK (!build ([] (meters_t s, meters_t x) {
      auto h = cross_slope (s, x);
      h.floor = std::numeric_limits<float>::quiet_NaN () * u::m;
      return h;
    }));
  }
}
