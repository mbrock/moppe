#include <moppe/game/market_outing.hh>

#include <moppe/environment.hh>
#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/capture_scripts.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_call.hh>
#include <moppe/game/market_company.hh>
#include <moppe/game/world_places.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <iostream>

namespace moppe::game::market {
  std::optional<Outing> Outing::find (const MarketDay& day,
                                      std::string_view town) {
    for (const auto& job : day.hauls) {
      const auto& origin = day.halls[job.load.hall];
      const auto& end = day.halls[job.unload.hall];
      if ((!town.empty () && town != origin.name) || !origin.bay.guest ||
          !end.bay.guest || !job.homeward ||
          job.load.passenger.points.empty () ||
          job.unload.passenger.points.empty ())
        continue;
      for (const auto& meal : day.suppers) {
        if (meal.hall != job.unload.hall || !meal.errand ||
            std::ranges::find (job.errands, *meal.errand) == job.errands.end ())
          continue;
        const auto& errand = day.errands[*meal.errand];
        if (errand.walk.points.size () < 2 || meal.walk.points.size () < 2)
          continue;
        // A garden box can arrive long before the second order.
        // Leave at an easy pace so we meet on the way. A guest who
        // hurries all the way to the fire may have to wait there for
        // the keeper to go out and bring back the other box.
        constexpr auto s = u::s;
        constexpr auto brisk = 2.45f * u::m / s;
        const auto start = job.unload.back + 3.f * s;
        if (start < meal.ready || start + 5.f * s > meal.at_table ||
            meal.walk.distance <= meters_t {} ||
            meal.at_table <= meal.leave_fire || meal.home <= meal.leave_table)
          continue;
        const auto distance = meal.walk.distance;
        const auto time =
          std::max (distance / brisk, meal.leave_fire + 112.f * s - start);
        const auto pace =
          std::clamp (scalar_value (distance / brisk / time), .51f, 1.f);
        // Allow for the turn, finishing the meal and boarding. Use
        // the whole walk unless a handover shortens the return.
        const auto speed = brisk * pace;
        const auto left = distance - speed * (meal.leave_fire - start);
        auto home = meal.home;
        if (left > 12.f * u::m) {
          const auto out = distance / (meal.at_table - meal.leave_fire);
          const auto back = distance / (meal.home - meal.leave_table);
          const auto met = left / (speed + out);
          home = std::min (home, meal.leave_fire + met + met * out / back);
        }
        if (home + distance / (2.f * u::m / s) + 75.f * s <
            job.homeward->depart)
          return Outing { job, errand, meal, pace * control_signal[one] };
      }
    }
    return {};
  }

  Outing::Intent Outing::guide (const ScriptStage& stage,
                                State& state,
                                seconds_t time,
                                InputFrame& input) const {
    using Part = State::Part;
    using Verb = Affordance::Verb;
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    constexpr auto ahead = 1.f * control_signal[one];
    const auto& session = stage.session;
    const auto& day = *stage.places.layout.market;
    const auto& logic = session.logic ();
    const auto& end = day.halls[job.unload.hall];
    const auto period = stage.ground.period ();
    const auto here = session.subject_position ();
    const auto clock = bus_time (logic);
    const auto now = phase (clock);
    const auto& run = day.traffic.runs[job.run];
    const auto* visit = logic.m_hospitality.last (meal.delivery);
    const bool home = visit && visit->shared;
    const auto& stop = home ? job.unload : job.load;
    const auto age = time - state.since;
    const auto leave = home ? job.homeward->depart : run.depart;
    const auto arrive = home ? job.homeward->arrive : run.arrive;
    const auto gap = [&] (plan_position_t q) {
      return length (terrain::torus_offset (plan (here), q, period));
    };
    const auto change = [&] (Part next, const char* text) -> Intent {
      if (environment ("MOPPE_MARKET_TRACE"))
        std::cerr << "moppe: outing " << seconds_value (time) << " s, " << text
                  << " at " << meters_value (x_of (here)) << " "
                  << meters_value (z_of (here)) << ", clock "
                  << seconds_value (now) << '\n';
      state.part = next;
      state.since = time;
      return {};
    };
    const auto press = [&] (Button button, Verb wanted) {
      const auto options =
        affordances (session, stage.ground.surface (), &stage.around);
      const auto action = options.for_button (button);
      if (!action || action->verb != wanted || action->refused)
        return false;
      if (button == Button::mount)
        input.toggle_mount = true;
      else
        input.use = true;
      return true;
    };
    const auto walk = [&] (const SiteTrail& path,
                           bool reverse = false,
                           control_signal_t pace = 1.f * control_signal[one]) {
      return Intent { .walk = &path, .reverse = reverse, .pace = pace };
    };
    const auto head = [&] (plan_position_t p) {
      return Intent { .face = p, .pace = ahead };
    };

    // There are no jumps between the test scenes. Each transition
    // needs the preceding walk, boarding, meal or wait to succeed.
    switch (state.part) {
    case Part::origin: {
      // Enter between the jambs, even if a garden path wraps
      // around the end of the counter within reach of the bench.
      const auto& hall = day.halls[job.load.hall];
      const auto aisle = hall.frame.local (here, period);
      if (gap (carrier.walk.points.back ()) < 3.47f * m &&
          hall.bay.side () * x_of (aisle) < .93f * m)
        return change (Part::seat, "at the scales");
      const auto level = [&] (plan_position_t p) {
        return y_of (stage.ground.on_ground (p));
      };
      const auto bearer = market::visit (day, carrier, now, period, level);
      const auto behind = gap (plan (bearer.walker.position));
      if (now < carrier.leave + 2.92f * s)
        return {};
      auto pace =
        std::clamp (.49f + .128f * (meters_value (behind) - 3.4f), .17f, .98f);
      if (now >= carrier.arrive - 1.4f * s)
        pace = .77f;
      return walk (carrier.walk, false, pace * control_signal[one]);
    }
    case Part::seat: {
      const auto& hall = day.halls[stop.hall];
      const auto seat = hall.frame.world (*hall.bay.guest);
      auto toe = plan (spatial::moved (
        seat, hall.frame.across (), hall.bay.side () * .91f * m));
      if (gap (toe) > .32f * m)
        return head (toe);
      if (press (Button::use, Verb::sit_bench))
        return change (Part::watching, "sat under the market roof");
      return { .face = plan (seat) };
    }
    case Part::watching:
      if (!logic.m_camp.resting || age < 3.93f * s)
        return {};
      if (now > leave - Call::boarding - .5f * s) {
        if (press (Button::mount, Verb::get_up))
          return change (Part::aisle, "up for the pickup");
      } else if (press (Button::use, Verb::wait_at_market))
        return change (Part::watching, "waited for the next arrival");
      return {};
    case Part::aisle: {
      if (logic.m_camp.resting || age < .9f * s)
        return {};
      const auto aisle = stop.passenger.points.back ();
      if (gap (aisle) > .36f * m)
        return head (aisle);
      return change (Part::door, "through the aisle");
    }
    case Part::door:
      if (gap (stop.passenger.points.front ()) < .95f * m &&
          press (Button::mount, Verb::board_pickup))
        return change (Part::riding, home ? "aboard for home" : "aboard");
      return walk (stop.passenger, true);
    case Part::riding:
      if (age < 2.32f * s)
        return {};
      if (now >= arrive + 1.87f * s) {
        if (logic.m_doing == Doing::on_foot () ||
            press (Button::mount, Verb::leave_pickup))
          return change (home ? Part::returning : Part::counter, "step down");
      } else if (now < leave && press (Button::use, Verb::await_driver))
        return change (Part::riding, "waited for the driver");
      else if (now > leave + (home ? 21.f : 6.f) * s &&
               press (Button::use, Verb::ride_ahead))
        return change (Part::riding, "rode on to the last bend");
      return {};
    case Part::counter: {
      if (age < 1.f * s)
        return {};
      if (gap (job.unload.passenger.points.back ()) > .44f * m)
        return walk (job.unload.passenger);
      return change (Part::at_table, "at the receiving table");
    }
    case Part::at_table: {
      if (now < job.unload.back + 1.34f * s)
        return { .face = plan (end.table ()) };
      const auto toe = meal.walk.points.front ();
      if (gap (toe) > .23f * m)
        return head (toe);
      if (press (Button::use, Verb::take_portion))
        return change (Part::supper, "lifted supper off the crate");
      return { .face = plan (meal.table.at) };
    }
    case Part::supper:
      if (!home)
        return { .supper = true };
      if (seconds_between (clock, *visit->shared) > 10.1f * s &&
          press (Button::mount, Verb::get_up))
        return change (Part::path, "back up the hill");
      return {};
    case Part::path:
      if (age < 1.2f * s || logic.m_camp.resting)
        return {};
      if (gap (meal.walk.points.front ()) < 1.92f * m)
        return change (Part::seat, "back in town");
      return walk (meal.walk, true);
    case Part::returning:
      if (age < 1.12f * s)
        return {};
      if (gap (job.load.passenger.points.back ()) > 1.22f * m)
        return walk (job.load.passenger);
      return change (Part::approach, "through the market again");
    case Part::approach:
      if (gap (carrier.walk.points.front ()) < 2.36f * m)
        return change (Part::home,
                       carrier.deck_length > meters_t {}
                         ? "back at the water"
                         : "back at the garden");
      return walk (carrier.walk, true);
    case Part::home:
      return { .face = carrier.walk.points.front () };
    }
    return {};
  }
}
