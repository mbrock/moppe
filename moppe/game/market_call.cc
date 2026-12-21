#include <moppe/game/market_call.hh>

#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>

namespace moppe::game::market {
  std::optional<Call> next_call (const MarketDay& day,
                                 position_t seat,
                                 plan_extent_t period,
                                 play_time_t clock) {
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    using Kind = Call::Kind;
    const auto now = phase (clock);
    std::optional<Call> next;
    std::uint32_t index = 0;
    const auto consider =
      [&] (std::size_t hall, Kind kind, seconds_t time, seconds_t lead) {
        // Give a stale button a different identity even across the
        // change of service. Never turn a missed minute into an hour.
        const auto slot = 2 * index++;
        if (hall >= day.halls.size ())
          return;
        const auto& h = day.halls[hall];
        if (!h.bay.guest)
          return;
        const auto p = h.frame.world (*h.bay.guest);
        if (length (terrain::torus_offset (plan (p), plan (seat), period)) >
              .47f * m ||
            abs (y_of (p) - y_of (seat)) > .74f * m)
          return;
        // Leave enough time to see the last steps and to stand up.
        auto left = std::max (time - lead, seconds_t {}) - now;
        const bool later = left < 1.f * s;
        if (later)
          left += round_time;
        if (!next || left < next->wait)
          next = Call { kind, hall, slot + later, left, later };
      };
    for (const auto& e : day.errands)
      consider (e.hall,
                e.goods == Goods::herring ? Kind::quay : Kind::garden,
                e.arrive,
                11.f * s);
    for (const auto& job : day.hauls) {
      consider (job.load.hall, Kind::loading, job.load.out, 6.f * s);
      const auto departure = day.traffic.runs[job.run].depart;
      consider (job.load.hall, Kind::departure, departure, Call::boarding);
      consider (
        job.unload.hall, Kind::van, day.traffic.runs[job.run].arrive, 10.f * s);
      if (job.homeward)
        consider (job.unload.hall,
                  Kind::homeward,
                  job.homeward->depart,
                  Call::boarding);
    }
    for (const auto& p : day.suppers) {
      consider (p.hall, Kind::supper, p.ready, (p.errand ? 7.f : -1.f) * s);
      if (p.second && p.second_ready > p.ready + 12.f * s)
        consider (p.hall, Kind::both, p.second_ready, 7.f * s);
    }
    for (const auto& pair : day.neighbours) {
      const auto slot = 2 * index++;
      if (!pair.at_seat (seat, period))
        continue;
      // Once the approach is in sight, let the visit play out. A
      // second press must not skip the exchange and the entire round.
      const auto lead = pair.join - 7.f * s;
      if (now > lead - 1.f * s && now < pair.separate + 3.f * s)
        continue;
      auto left = lead - now;
      const bool later = left < 1.f * s;
      if (later)
        left += round_time;
      if (!next || left < next->wait)
        next = Call { Kind::neighbours, {}, slot + later, left, later };
    }
    return next;
  }
}
