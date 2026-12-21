#include <moppe/game/footfall.hh>

#include <moppe/game/market.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::market {
  std::optional<std::size_t> Footfall::witness (const MarketDay& day,
                                                plan_extent_t period,
                                                std::optional<position_t> seat,
                                                seconds_t now,
                                                scale_factor_t rain,
                                                seconds_t dt) {
    constexpr auto enough = 3.f * u::s;
    std::optional<std::size_t> here;
    if (seat && rain > scale_factor_t {})
      for (std::size_t i = 0; i < day.neighbours.size (); ++i) {
        const auto& n = day.neighbours[i];
        if (!n.roof && n.worn && now >= n.join && now < n.separate &&
            n.at_seat (*seat, period)) {
          here = i;
          break;
        }
      }
    if (here != watching) {
      watching = here;
      exposed = {};
    }
    if (!here || exposed >= enough)
      return {};
    exposed += std::min (dt, .25f * u::s) *
               std::min (1.f, rain.numerical_value_in (one));
    return exposed >= enough ? here : std::nullopt;
  }

  Crossing course (const std::vector<plan_position_t>& path,
                   std::optional<plan_position_t> pause) {
    constexpr auto m = u::m;
    if (path.size () < 2)
      return {};
    meters_t total {};
    for (std::size_t i = 1; i < path.size (); ++i)
      total += length (path[i] - path[i - 1]);
    if (total < 12.f * m || total > 435.f * m)
      return {};
    Crossing out;
    out.pause = pause;
    out.line.reserve (Crossing::intervals + 1);
    out.line.push_back (path.front ());
    auto d = meters_t {};
    for (std::size_t i = 1; i < path.size (); ++i) {
      const auto step = path[i] - path[i - 1];
      const auto len = length (step);
      if (len <= meters_t {})
        continue;
      while (out.line.size () < Crossing::intervals) {
        const auto mark = total * int (out.line.size ()) / Crossing::intervals;
        if (d + len < mark)
          break;
        out.line.push_back (path[i - 1] +
                            step * scalar_value ((mark - d) / len));
      }
      d += len;
    }
    out.line.push_back (path.back ());
    return out;
  }

  bool Crossing::follows (const Crossing& other) const {
    // The width of a clearing at any one place, but closer than
    // the width of the lane over the walk as a whole.
    if (line.size () != intervals + 1 || other.line.size () != line.size ())
      return false;
    square_meters_t total {};
    for (int i = 0; i <= intervals; ++i) {
      const auto delta = length (line[i] - other.line[i]);
      if (delta > 6.f * u::m)
        return false;
      total += delta * delta;
    }
    return total <= (intervals + 1) * 2.85f * 2.85f * u::m2;
  }

  Traces::Change Traces::add (Crossing walk) {
    if (walk.line.size () != Crossing::intervals + 1)
      return Change::none;
    if (walk.follows (worn) && (worn.pause || !walk.pause))
      return Change::none;
    if (walk.follows (once)) {
      for (std::size_t i = 0; i < walk.line.size (); ++i)
        walk.line[i] = walk.line[i] + (once.line[i] - walk.line[i]) / 2;
      if (!walk.pause)
        walk.pause = once.pause;
      worn = std::move (walk);
      once = {};
      return Change::confirmed;
    }
    once = std::move (walk);
    return Change::first;
  }

  std::optional<Crossing> Footfall::step (const MarketDay& day,
                                          plan_extent_t period,
                                          std::optional<plan_position_t> foot,
                                          bool planted,
                                          seconds_t dt) {
    constexpr auto m = u::m;
    constexpr auto radius = 1.67f * m;
    const auto cancel = [&] {
      pair.reset ();
      pause.reset ();
      points.clear ();
      distance = {};
      resting = longest = airborne = {};
    };
    remaining = std::max (remaining - dt, seconds_t {});
    if (pair && (*pair >= day.neighbours.size () || (!foot || points.empty ())))
      cancel ();
    if (!foot)
      return {};
    if (!planted) {
      airborne += dt;
      if (airborne > .53f * u::s)
        cancel ();
      return {};
    }
    airborne = {};
    if (!pair) {
      for (std::size_t i = 0; i < day.neighbours.size (); ++i) {
        const auto& n = day.neighbours[i];
        const auto& line = n.walk.points;
        for (bool back : { false, true }) {
          const auto start = back ? line.back () : line.front ();
          if (length (terrain::torus_offset (start, *foot, period)) > radius)
            continue;
          pair = i;
          reverse = back;
          points.push_back (start);
          return {};
        }
      }
      return {};
    }
    const auto& n = day.neighbours[*pair];
    const auto& line = n.walk.points;
    const auto from = reverse ? line.back () : line.front ();
    const auto to = reverse ? line.front () : line.back ();
    const auto q = terrain::nearest_image (*foot, points.back (), period);
    const auto stride = length (q - points.back ());
    if (distance > std::min (432.f * m, n.walk.distance * 1.35f + 4.f * m) ||
        stride > 3.65f * m ||
        (distance > 4.f * m && length (q - from) < radius)) {
      cancel ();
      return {};
    }
    if (length (q - to) <= radius) {
      points.push_back (to);
      if (reverse)
        std::ranges::reverse (points);
      auto out = course (points, pause);
      // Leave the two ends in the same frame until the caller has
      // stored this walk. The next step starts the return journey.
      points.clear ();
      pause.reset ();
      distance = {};
      resting = longest = {};
      if (!out.line.empty ())
        return out;
      return {};
    }
    if (stride >= .836f * m) {
      points.push_back (q);
      distance += stride;
      resting = {};
    } else {
      resting += dt;
      if (resting > 2.35f * u::s && resting > longest &&
          length (q - from) > 8.f * m && length (q - to) > 8.f * m) {
        longest = resting;
        pause = q;
      }
    }
    return {};
  }
}
