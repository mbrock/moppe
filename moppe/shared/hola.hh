#pragma once

#include <moppe/shared/site_frame.hh>

namespace moppe::game::hola {
  // Millimetres in the site plan's east/south axes. Each doorway is
  // centred on its own +Z, facing the deck or the central garden.
  constexpr auto mm = .001f * u::m;
  struct Yurt {
    int x, z, radius, degrees;
    SiteFrame frame (const SiteFrame& plot) const {
      const radians_t angle = degrees * u::deg;
      return { plot.world (displacement (x * mm, {}, z * mm)),
               unit_direction (
                 direction_value (plot.forward) * libm::cos (angle) +
                 direction_value (plot.across ()) * libm::sin (angle)) };
    }
  };
  constexpr Yurt tents[] { { -15000, -8000, 3650, 58 },
                           { 5000, -8000, 3650, -58 },
                           { -17000, 2600, 4250, 90 } };
  constexpr int panels = 24;
  constexpr auto turn = 6.2831853f * u::rad / panels;
  constexpr int pools[] { -7500, -2500 };
  constexpr int palms[][2] {
    { -22500, -9900 }, { -11100, -15100 }, { -2000, -16000 }, { 7900, -15300 },
    { 18400, -14800 }, { 22300, -4200 },   { 11500, 100 },    { 5500, -1900 },
    { -22200, 5300 },  { -13400, 17400 },  { 22700, 14900 }
  };
  inline const auto stones = displacement ({}, 1150 * mm, -1350 * mm);
}
