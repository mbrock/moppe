#include <moppe/game/site_trail.hh>

#include <moppe/shared/place_ground.hh>
#include <moppe/spatial/geometry.hh>

#include <algorithm>
#include <array>

namespace moppe::game {
  void SiteTrail::place_post (const PlaceGround& ground,
                              plan_direction_t sight) {
    // See the face of the board from beside the bike. If the trail runs
    // ahead, put the sign across from it. If it doubles back, put the
    // sign on the side it turns to.
    using spatial::left_of;
    const auto home = points.front ();
    const auto first = direction_of (points[1] - home);
    auto side = left_of (sight);
    if ((dot (plan_value (first), plan_value (side)) < 0.f) !=
        (dot (plan_value (first), plan_value (sight)) > 0.f))
      side = -side;
    const auto dry = [&] (plan_position_t p) {
      return ground.water (p) + .18f * u::m < ground.ground (p);
    };
    int best = -1;
    for (auto out : { 4.f, 2.f, 6.f, 0.f, 8.f })
      for (auto across : { 3.4f, -3.4f, 4.8f, -4.8f, 2.5f, -2.5f }) {
        const auto d = along (sight, out * u::m) + along (side, across * u::m);
        const auto p = home + d;
        // A post beside a road must stay on the verge. On the bank,
        // leave room for the water's edge between terrain samples.
        const auto road =
          ground.roads ? ground.roads->nearest (p) : terrain::RoadSample {};
        const bool verge =
          !road.found ||
          abs (road.across) > road.half_width + road.shoulder + .4f * u::m;
        const auto off = meters_t (abs (dot (d, left_of (first))));
        const bool bank = std::ranges::all_of (
          std::array { sight, -sight, side, -side },
          [&] (auto way) { return dry (p + along (way, 1.4f * u::m)); });
        const int score =
          8 * dry (p) + 4 * verge + 2 * bank + (off > 1.4f * u::m);
        if (score > best) {
          post = p;
          best = score;
        }
        if (score == 15)
          return;
      }
  }
}
