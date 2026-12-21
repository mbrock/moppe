#include <moppe/game/market_chart.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_company.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::market {
  const Haul* last_pickup (const MarketDay& day, std::size_t hall) {
    const Haul* last = nullptr;
    for (const auto& job : day.hauls)
      if (job.unload.hall == hall && job.homeward &&
          (!last || job.homeward->depart > last->homeward->depart))
        last = &job;
    return last;
  }

  Reading chart (const MarketDay& day,
                 const GameLogicState& logic,
                 position_t here,
                 plan_extent_t period) {
    constexpr auto m = u::m;
    const auto clock = bus_time (logic);
    const auto now = phase (clock);
    if (logic.m_doing == Doing::on_market_run () &&
        logic.m_bus < day.hauls.size ()) {
      const auto& job = day.hauls[logic.m_bus];
      const auto leg = job.leg (day.traffic.runs[job.run], now);
      return { .hall = leg.to.hall,
               .service = &job,
               .aboard = true,
               .back = leg.to.hall == job.load.hall };
    }

    Reading out;
    const auto& help = logic.m_hospitality;
    if (const auto* visit = invitation (&day, help, clock, here, period)) {
      out.trail = visit;
      out.hall = visit->hall;
    } else {
      auto nearest = 46.f * m;
      for (std::size_t i = 0; i < day.halls.size (); ++i) {
        const auto d = length (terrain::torus_offset (
          plan (here), plan (day.halls[i].table ()), period));
        if (d < nearest) {
          out.hall = i;
          nearest = d;
        }
      }
    }

    // Once we have eaten, lay the thread back to the passenger door.
    // Nobody offers a connection that has already gone. Leave the
    // sheet alone if we are off on a different walk.
    if (!out.trail && !help.carrying && !help.book.empty ()) {
      std::optional<play_time_t> latest;
      for (const auto& p : day.suppers) {
        const auto* note = help.last (p.delivery);
        if (!note || !note->shared || *note->shared > clock ||
            (latest && *latest >= *note->shared) ||
            std::floor (seconds_into_play (*note->shared) /
                        seconds_value (round_time)) !=
              std::floor (seconds_into_play (clock) /
                          seconds_value (round_time)))
          continue;
        const auto gap = length (
          terrain::torus_offset (plan (here), plan (p.fire.at), period));
        if (gap > p.walk.distance + 38.f * m ||
            (out.hall && *out.hall != p.hall))
          continue;
        if (const auto* job = last_pickup (day, p.hall);
            job && now < job->homeward->depart) {
          latest = *note->shared;
          out = { .hall = p.hall,
                  .service = job,
                  .trail = &p,
                  .back = true,
                  .after_supper = true };
        }
      }
    }
    if (out.hall && !out.service)
      for (const auto& job : day.hauls) {
        if (job.load.hall == *out.hall || job.unload.hall == *out.hall) {
          out.service = &job;
          out.back = job.unload.hall == *out.hall;
          break;
        }
      }
    return out;
  }

  std::optional<Sheet>
  unfold (const MarketDay& day, Reading reading, plan_extent_t period) {
    if (!reading.hall || *reading.hall >= day.halls.size ())
      return {};
    const auto start = plan (day.halls[*reading.hall].table ());
    auto x = x_of (start), z = z_of (start);
    auto right = x, bottom = z;
    const auto add = [&] (plan_position_t p) {
      p = terrain::nearest_image (p, start, period);
      x = std::min (x, x_of (p));
      z = std::min (z, z_of (p));
      right = std::max (right, x_of (p));
      bottom = std::max (bottom, z_of (p));
    };
    if (reading.aboard && reading.service) {
      for (auto p : reading.service->itinerary)
        add (p);
    } else if (reading.trail) {
      for (auto p : reading.trail->walk.points)
        add (p);
    } else {
      for (const auto& e : day.errands)
        if (e.hall == *reading.hall)
          for (auto p : e.walk.points)
            add (p);
      if (reading.service)
        add ((reading.back ? reading.service->unload : reading.service->load)
               .parking.frame.at);
    }
    const auto width = std::max (right - x, bottom - z);
    return Sheet { plan_position ((x + right) / 2, (z + bottom) / 2),
                   std::max (165.f * u::m, width * 1.65f) };
  }
}
