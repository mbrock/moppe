#include <moppe/game/site_trail.hh>

#include <moppe/game/places.hh>
#include <moppe/shared/place_ground.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  std::vector<plan_position_t> round_site_walk (
    std::span<const plan_position_t> knots,
    nxt::function_ref<bool (plan_position_t, plan_position_t)> clear) {
    std::vector<plan_position_t> walk;
    walk.reserve (knots.size ());
    for (std::size_t i = 0; i < knots.size (); ++i) {
      const auto p = knots[i];
      if (i == 0 || i + 1 == knots.size ()) {
        walk.push_back (p);
        continue;
      }
      const auto in = p - knots[i - 1], out = knots[i + 1] - p;
      const auto leg = std::min (length (in), length (out));
      if (leg < .85f * u::m) {
        walk.push_back (p);
        continue;
      }

      // Trim less than half of either leg. A quadratic through the two
      // cuts, controlled by the original corner, departs furthest at its
      // midpoint by trim * |outgoing - incoming| / 4. Leave at least
      // 32 cm of the original 57 cm tread on the inside of a bend.
      const auto a = direction_of (in), b = direction_of (out);
      const auto spread = length (plan_value (b) - plan_value (a));
      if (spread < .08f || spread > 1.65f) {
        walk.push_back (p);
        continue;
      }
      const auto trim =
        std::min<meters_t> ({ .4f * leg, 2.4f * u::m, (1.f / spread) * u::m });
      const auto from = along (a, -trim), to = along (b, trim);
      const int steps = std::max (int (std::ceil (spread * 5.f)),
                                  int (std::ceil (meters_value (trim) * 3.f)));
      const auto before = walk.size ();
      walk.push_back (p + from);
      for (int j = 1; j <= steps; ++j) {
        const auto t = float (j) / steps;
        const auto q = p + (from * ((1.f - t) * (1.f - t)) + to * (t * t));
        if (!clear (walk.back (), q)) {
          walk.resize (before);
          walk.push_back (p);
          break;
        }
        walk.push_back (q);
      }
    }
    return walk;
  }

  std::vector<std::vector<plan_position_t>>
  SiteTrail::treads (const terrain::RoadSurface& roads,
                     std::size_t first) const {
    // At the fork a painted path must not win the nearest-segment
    // test over the cut of an old path. Leave twice the batter clear
    // so even the bisector lies beyond the foot of the old slope.
    using Roads = terrain::RoadSurface;
    const auto free = [&] (plan_position_t p) {
      const auto lane = roads.nearest (p);
      if (!lane.found ||
          (!lane.benched && lane.kind != terrain::Road::Kind::Road))
        return true;
      const auto toe = lane.half_width + lane.shoulder + 1.6f * Roads::blend;
      return abs (lane.across) >= 2 * toe + .25f * u::m;
    };
    std::vector<std::vector<plan_position_t>> strips;
    std::vector<plan_position_t> line;
    const auto finish = [&] {
      if (line.size () > 1)
        strips.push_back (std::move (line));
      line.clear ();
    };
    const auto& path = points;
    if (first >= path.size ())
      return {};
    for (std::size_t i = first + 1; i < path.size (); ++i) {
      const auto a = path[i - 1];
      const auto step = path[i] - a;
      const int n = int (std::ceil (meters_value (length (step)) / .45f));
      if (n == 0)
        continue;
      auto last = a;
      for (int j = 0; j <= n; ++j) {
        const auto p = a + step * j / n;
        if (!free (p)) {
          if (!line.empty () && line.back () != last)
            line.push_back (last);
          finish ();
        } else if (line.empty () || j == n) {
          line.push_back (p);
        }
        last = p;
      }
    }
    finish ();
    return strips;
  }

  void SiteTrail::clear_way (PlacesPlan& places,
                             const PlaceGround& land,
                             meters_t radius,
                             std::size_t first) const {
    if (first >= points.size () || radius <= meters_t {})
      return;
    for (std::size_t i = first + 1; i < points.size (); ++i) {
      const auto d = points[i] - points[i - 1];
      const int count = int (std::ceil (scalar_value (length (d) / radius)));
      for (int j = 0; j < count; ++j) {
        const auto q =
          terrain::wrap (points[i - 1] + d * j / count, land.period);
        places.clearings.push_back (
          { terrain::at_elevation (q, land.ground (q)), radius });
      }
    }
  }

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
