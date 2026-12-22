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

  // Garden fixtures, at the same plan positions as RigaWalkways.
  constexpr int plunge_z = -8200, water_line = 915, platform = 1010;
  constexpr int showers[] { -8900, -6600, -3400, -1100 };
  constexpr int shower_z = -710, shower_head = 2400;
  constexpr int clock[] { -5000, -3890 };
  constexpr int clock_face = 2110;
  constexpr int loungers[] { 14600, 17000, 19400 };
  constexpr int lounger_z = -8000;
  constexpr int daybeds[] { 14000, 17000, 20000, -20300, -18000, -15700 };
  constexpr int daybed_z = 14000;
  // Eleven armchairs face a round stage from one side.
  constexpr int stage[] { 8700, 3800 };
  constexpr int stage_radius = 1840, circle_radius = 3020;
  constexpr int lantern[] { 1900, 4100 };
  constexpr int bar[] { 15000, 1250 };
  constexpr int table[] { 17100, 4450 };
  constexpr int stool_x = 14850, stool_step = 900, stool_z = 1050;
}
