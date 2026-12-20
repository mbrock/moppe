#include <moppe/game/market_ride.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_driver.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <limits>

namespace moppe::game::market {
  plan_position_t door (spatial::PlanFrame frame) {
    return frame.world (-1.68f * u::m, .26f * u::m);
  }

  namespace hitch {
    using Verb = Affordance::Verb;
    using Moment = Affordance::Moment;
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    constexpr auto run_up = 3.7f * s;
    constexpr auto last_bit = 10.4f * s;

    const MarketDay* today (const Surroundings& here) {
      return here.places && here.surface ? here.places->market.get () : nullptr;
    }
    MachineBody body (MotorWay::Motion motion,
                      const map::SurfaceGeometry& ground,
                      position_t near,
                      plan_extent_t period) {
      const auto pose = motion.pose ([&] (plan_position_t p) {
        return mov::mesh_contact (ground, p).height;
      });
      return { .machine = Machine::pickup,
               .position = terrain::nearest_image (pose.position, near, period),
               .forward = pose.forward,
               .up = pose.up,
               .velocity = pose.velocity,
               .mass = 1800.f * u::kg,
               .bumpers = machine_kind (Machine::pickup).bumpers };
    }
    void sit (GameLogicState& logic, const MachineBody& truck) {
      const auto seat = machine_kind (Machine::pickup).passenger_seat;
      logic.m_seat_position = truck.point (*seat);
      logic.m_seat_heading = truck.forward;
      logic.m_seat_up = truck.up;
      logic.m_seat_velocity = truck.velocity;
    }
    void step_down (GameSession& session,
                    const Surroundings& here,
                    const Handling& stop) {
      auto& logic = session.logic ();
      const auto& day = *today (here);
      const auto feet = terrain::nearest_image (door (stop.parking.frame),
                                                plan (logic.m_seat_position),
                                                here.places->period);
      const auto level = mov::mesh_contact (*here.surface, feet).height;
      const auto point = at_height (feet, level + .053f * m);
      const auto hall = terrain::nearest_image (
        day.halls[stop.hall].frame.at, point, here.places->period);
      session.walker ().spawn (point, spatial::level_dir (hall - point));
      session.set_mode (Doing::on_foot ());
      logic.m_bus_alight = false;
      logic.m_fp_eye = session.walker ().eye_position ();
    }
  }

  void offer_ride (Affordances& list,
                   const GameSession& session,
                   const Surroundings& here) {
    using namespace hitch;
    const auto* day = today (here);
    if (!day || day->hauls.empty ())
      return;
    const auto& logic = session.logic ();
    const auto now = phase (bus_time (logic));
    if (logic.m_doing == Doing::on_market_run ()) {
      const auto k = logic.m_bus;
      if (k >= day->hauls.size ())
        return;
      const auto& job = day->hauls[k];
      const auto run = job.leg (day->traffic.runs[job.run], now);
      const bool early = now <= run.depart;
      const bool there = now >= run.arrive;
      // Waiting advances public transport, as at a ferry. Never
      // advance a companion's clock just to shorten our own journey.
      const bool own_clock = here.companions.empty () && !here.companion_clock;
      if (own_clock && now < run.depart - run_up - 1.f * s)
        list.offer (
          { .verb = Verb::await_driver, .button = Button::use, .object = k });
      else if (own_clock && now >= run.depart + run.turning_out + 1.f * s &&
               now < run.arrive - run.turning_in - last_bit - 1.f * s)
        list.offer (
          { .verb = Verb::ride_ahead, .button = Button::use, .object = k });
      const auto moment = early                ? Moment::ordinary
                          : there              ? Moment::step_down
                          : logic.m_bus_alight ? Moment::stay_on
                                               : Moment::request_stop;
      list.offer ({ .verb = Verb::leave_pickup,
                    .button = Button::mount,
                    .object = k,
                    .moment = moment });
      return;
    }
    if (logic.m_doing != Doing::on_foot () || logic.m_camp.resting ||
        logic.m_hospitality.carrying || session.walker ().swimming () ||
        logic.m_fire_hose || session.hauling () ||
        session.carry.load != Load::none || session.carry.carried_by ||
        line_out (logic.m_fishing.line) ||
        logic.m_shore_repair.place == ShoreRepair::Place::carried)
      return;
    const auto period = here.places->period;
    const auto feet = session.walker ().position ();
    for (std::size_t k = 0; k < day->hauls.size (); ++k) {
      const auto& job = day->hauls[k];
      const auto run = job.leg (day->traffic.runs[job.run], now);
      if (now >= run.depart || k > std::numeric_limits<std::uint8_t>::max ())
        continue;
      const auto frame = run.from.parking.frame;
      const auto q = door (frame);
      const auto d = terrain::torus_offset (q, plan (feet), period);
      if (length (d) > 1.94f * m || x_of (frame.local_offset (d)) > 1.12f * m ||
          abs (y_of (feet) - mov::mesh_contact (*here.surface, q).height) >
            .83f * m)
        continue;
      if (std::ranges::any_of (here.companions, [&] (const auto& peer) {
            return peer.mode == Doing::on_market_run () && peer.bus == k;
          }))
        continue;
      list.prefer ({ .verb = Verb::board_pickup,
                     .button = Button::mount,
                     .object = static_cast<std::uint32_t> (k) });
      return;
    }
  }

  void follow_ride (GameSession& session, const Surroundings& here) {
    using namespace hitch;
    auto& logic = session.logic ();
    if (logic.m_doing != Doing::on_market_run ())
      return;
    const auto* day = today (here);
    if (!day || logic.m_bus >= day->hauls.size ()) {
      session.set_mode (Doing::on_foot ());
      logic.m_bus_alight = false;
      return;
    }
    const auto& job = day->hauls[logic.m_bus];
    const auto& run = day->traffic.runs[job.run];
    const auto now = phase (bus_time (logic));
    const auto leg = job.leg (run, now);
    // At the last stop the passenger can stay to see the unloading.
    // End the ride before the next market day can take the vehicle back.
    if (now >= leg.arrive && (logic.m_bus_alight || now >= leg.alight)) {
      step_down (session, here, leg.to);
      return;
    }
    const auto car = body (job.at (run, now),
                           *here.surface,
                           logic.m_seat_position,
                           here.places->period);
    sit (logic, car);
  }

  void take_ride (const Affordance& a,
                  GameSession& session,
                  const Surroundings& here) {
    using namespace hitch;
    Affordances fresh;
    offer_ride (fresh, session, here);
    if (!fresh.matching (a))
      return;
    const auto& day = *today (here);
    const auto& job = day.hauls[a.object];
    auto& logic = session.logic ();
    const auto now = phase (bus_time (logic));
    const auto run = job.leg (day.traffic.runs[job.run], now);
    if (a.verb == Verb::board_pickup) {
      logic.m_bus = static_cast<std::uint8_t> (a.object);
      logic.m_bus_seat = 0;
      logic.m_bus_alight = false;
      logic.m_seat_position = session.walker ().position ();
      session.clear_controls ();
      session.set_mode (Doing::on_market_run ());
      follow_ride (session, here);
    } else if (a.verb == Verb::leave_pickup) {
      if (now <= run.depart || now >= run.arrive)
        step_down (session, here, now >= run.arrive ? run.to : run.from);
      else
        logic.m_bus_alight = !logic.m_bus_alight;
    } else {
      const auto target = a.verb == Verb::await_driver
                            ? run.depart - run_up
                            : run.arrive - run.turning_in - last_bit;
      logic.m_bus_lead += duration_t (target - now);
      follow_ride (session, here);
      session.settle_camera (*here.surface);
    }
  }

  void each_truck (const GameLogicState& logic,
                   const MarketDay& day,
                   const map::SurfaceGeometry& ground,
                   position_t near,
                   plan_extent_t period,
                   const std::function<void (const MachineBody&)>& emit) {
    const auto t = phase (bus_time (logic));
    for (const auto& job : day.hauls) {
      const auto& run = day.traffic.runs[job.run];
      const auto motion = job.at (run, t);
      if (length (terrain::torus_offset (
            plan (near), motion.frame.at, period)) <= 110.f * u::m)
        emit (hitch::body (motion, ground, near, period));
    }
  }
}
