#include <moppe/game/keeper.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_call.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>

namespace moppe::game::market {
  const Welcome* Hospitality::last (std::size_t delivery) const {
    const auto i = std::ranges::find (book, delivery, &Welcome::delivery);
    return i == book.end () ? nullptr : &*i;
  }

  void Hospitality::give (play_time_t clock,
                          std::optional<SiteFrame> meeting,
                          std::optional<SiteFrame> put_down) {
    if (!carrying)
      return;
    auto i = std::ranges::find (book, carrying->delivery, &Welcome::delivery);
    auto& w = i == book.end () ? book.emplace_back () : *i;
    w.delivery = carrying->delivery;
    w.given = clock;
    w.collected = carrying->collected;
    w.meeting = meeting;
    w.put_down = put_down;
    ++w.visits;
    w.shared.reset ();
    w.started.reset ();
    carrying.reset ();
  }

  void
  watch_keeper (GameSession& session, const Surroundings& here, seconds_t dt) {
    auto& logic = session.logic ();
    auto& help = logic.m_hospitality;
    if (help.book.empty () && help.in_company == proportion_t {})
      return;
    const auto together = [&] {
      const auto* day = here.places ? here.places->market.get () : nullptr;
      if (!day || help.carrying || logic.m_doing != Doing::on_foot () ||
          logic.m_camp.resting)
        return 0.f;
      const auto now = bus_time (logic);
      const auto at = session.walker ().position ();
      const auto period = here.places->period;
      for (const auto& p : day->suppers) {
        const auto* note = help.last (p.delivery);
        if (!note || !note->meeting || note->shared || note->given > now ||
            seconds_between (now, note->given) > phase (now))
          continue;
        const auto other = wayfarer (p, help, now);
        if (!other || !other->homeward)
          continue;
        const auto to = terrain::torus_offset (plan (at), other->at, period);
        const auto gap = length (to);
        if (gap < .2f * u::m || gap > 17.f * u::m)
          continue;
        const auto look = plan (along (session.walker ().heading (), gap));
        const auto face = scalar_value (dot (to, look) / (gap * gap));
        return smoothstep (.31f, .85f, face) *
               (1.f - smoothstep (8.f, 17.f, meters_value (gap)));
      }
      return 0.f;
    };
    const auto t = together () * proportion[one];
    help.in_company +=
      (t - help.in_company) *
      smoothing_alpha (3.f / u::s, dt).numerical_value_in (one);
    if (help.in_company < .0001f * proportion[one])
      help.in_company = {};
  }

  namespace welcome {
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    using Verb = Affordance::Verb;
    constexpr auto approach = 12.f * s;
    Homecoming scene (const Provisions& p,
                      const GameLogicState& logic,
                      const Surroundings& here,
                      std::optional<position_t> passer = {}) {
      return keeper (
        p,
        logic.m_hospitality,
        bus_time (logic),
        here.places->period,
        [&] (plan_position_t q) {
          return mov::mesh_contact (*here.surface, q).height;
        },
        passer);
    }
  }

  void offer_portion (Affordances& list,
                      const GameSession& session,
                      const Surroundings& here) {
    using namespace welcome;
    const auto& logic = session.logic ();
    if (!here.places || !here.places->market || !here.surface ||
        logic.m_doing != Doing::on_foot () || session.walker ().swimming () ||
        logic.m_fire_hose || session.hauling () ||
        session.carry.load != Load::none || session.carry.carried_by ||
        line_out (logic.m_fishing.line) ||
        logic.m_shore_repair.place == ShoreRepair::Place::carried)
      return;
    const auto& trips = here.places->market->suppers;
    const auto& helping = logic.m_hospitality;
    const auto& hand = helping.carrying;
    const auto now = phase (bus_time (logic));
    const auto& seat = logic.m_camp.place_rest;
    const bool seated = logic.m_camp.resting;
    if (seated && (seat.kind != PlaceRest::Kind::bench ||
                   place_rest_load (logic.m_camp, logic.m_total_time) <
                     .97f * proportion[one]))
      return;
    if (seated && !seat.fireside) {
      if (!hand && here.companions.empty () && !here.companion_clock) {
        const auto call = next_call (*here.places->market,
                                     seat.seat,
                                     here.places->period,
                                     bus_time (logic));
        if (call)
          list.prefer ({ .verb = Verb::wait_at_market,
                         .button = Button::use,
                         .object = call->slot });
      }
      return;
    }
    const auto feet = seated ? seat.seat : session.walker ().position ();
    const auto close = [&] (position_t p, meters_t radius) {
      return length (terrain::torus_offset (
               plan (feet), plan (p), here.places->period)) <= radius &&
             abs (y_of (feet) - y_of (p)) < 1.65f * m;
    };
    for (std::size_t k = 0; k < trips.size (); ++k) {
      const auto& p = trips[k];
      const auto offer = [&] (Verb verb) {
        list.prefer ({ .verb = verb,
                       .button = Button::use,
                       .object = static_cast<std::uint32_t> (k) });
      };
      if (seated) {
        const auto* visit = helping.last (p.delivery);
        if (!close (p.fire.at, 2.45f * m) || !visit)
          continue;
        const auto who = scene (p, logic, here);
        if (!who.helped || who.shared)
          continue;
        if (who.laid)
          return offer (Verb::share_supper);
        // Until the host gets up the guest may ask to cook what they
        // brought. This takes real time, even with other players nearby.
        if (p.second && !visit->meeting && !visit->started &&
            phase (visit->collected) < p.second_ready &&
            now < p.leave_fire - 3.37f * s &&
            who.sitting > .97f * proportion[one])
          list.offer ({ .verb = Verb::start_supper,
                        .button = Button::fire,
                        .object = static_cast<std::uint32_t> (k) });
        if (now < who.home - approach - 1.f * s && here.companions.empty () &&
            !here.companion_clock)
          return offer (Verb::wait_at_fire);
        continue;
      }
      const auto local = p.table.local (feet, here.places->period);
      const bool at_counter =
        close (p.table.at, 1.12f * m) && z_of (local) < -.13f * m;
      if (!hand) {
        if (at_counter && scene (p, logic, here).at_counter)
          return offer (Verb::take_portion);
        continue;
      }
      if (hand->delivery != p.delivery)
        continue;
      if (close (p.fire.at, 2.56f * m))
        return offer (Verb::leave_portion);
      if (at_counter && now < p.leave_table - 2.94f * s && now >= p.ready)
        return offer (Verb::return_portion);
      if (p.cupboard && now + 1.48f * s < p.cupboard->meet) {
        const auto& shelf = p.cupboard->shelf;
        const auto q = shelf.local (feet, here.places->period);
        if (close (shelf.at, .91f * m) && z_of (q) < -.29f * m &&
            abs (x_of (q)) < .54f * m)
          return offer (Verb::store_portion);
      }
      if (now < p.leave_fire || now > p.at_table ||
          length (terrain::torus_offset (
            plan (feet), plan (p.fire.at), here.places->period)) >
            p.walk.distance + 4.f * m)
        continue;
      const auto who = scene (p, logic, here, feet);
      if (who.can_meet && close (who.walker.position, 1.88f * m))
        return offer (Verb::give_portion);
    }
  }

  void take_portion (const Affordance& a,
                     GameSession& session,
                     const Surroundings& here) {
    using namespace welcome;
    Affordances fresh;
    offer_portion (fresh, session, here);
    if (!fresh.matching (a))
      return;
    auto& logic = session.logic ();
    const auto clock = bus_time (logic);
    if (a.verb == Verb::wait_at_market) {
      const auto call = next_call (*here.places->market,
                                   logic.m_camp.place_rest.seat,
                                   here.places->period,
                                   clock);
      if (call)
        logic.m_bus_lead += duration_t (call->wait);
      return;
    }
    const auto& p = here.places->market->suppers[a.object];
    auto& help = logic.m_hospitality;
    if (a.verb == Verb::take_portion) {
      help.carrying = Portion { p.delivery, clock };
    } else if (a.verb == Verb::return_portion) {
      help.carrying.reset ();
    } else if (a.verb == Verb::leave_portion) {
      help.give (clock, {});
    } else if (a.verb == Verb::store_portion || a.verb == Verb::give_portion) {
      WalkerPose w;
      w.position = session.walker ().position ();
      w.heading = session.walker ().heading ();
      const auto from =
        hold_portion (w, p, clock, *help.carrying, here.places->period);
      if (a.verb == Verb::store_portion)
        help.give (clock, p.cupboard->shelf, from);
      else
        help.give (clock, from);
    } else if (a.verb == Verb::start_supper) {
      for (auto& visit : help.book)
        if (visit.delivery == p.delivery) {
          visit.started = clock;
          break;
        }
    } else if (a.verb == Verb::wait_at_fire) {
      const auto until = scene (p, logic, here).home - approach;
      logic.m_bus_lead += duration_t (until - phase (clock));
    } else if (a.verb == Verb::share_supper) {
      for (auto& visit : help.book)
        if (visit.delivery == p.delivery) {
          visit.shared = clock;
          ++help.meals;
          logic.m_body.eat ((both_orders (p, visit) ? .5f : .32f) *
                            proportion[one]);
          break;
        }
    }
  }
}
