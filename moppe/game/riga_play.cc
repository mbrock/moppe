#include <moppe/game/riga_play.hh>
#include <moppe/game/yard.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hola_play.hh>
#include <moppe/game/irrigation_play.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/platform/input.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/riga_walk.hh>
#include <moppe/shared/sand_digger.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::riga {
  namespace {
    using A = RigaAction;
    constexpr auto full = 1.f * proportion[one];

    plan_extent_t period_of (const Surroundings& around) {
      return around.places ? around.places->period : plan_extent_t {};
    }

    bool can_reach_barrow (const KalnaSite& k,
                           const YardPlay& garden,
                           position_t feet,
                           plan_extent_t period) {
      const auto& door = garden.doors[yard::store];
      if (door.open && door.travel > .85f * full)
        return true;
      if (!garden.parked)
        return false;
      const auto shell = yard::room (k, yard::store);
      const auto inside = [&] (position_t p) {
        const auto at = shell.local (p, period);
        return abs (x_of (at)) < 3.04f * u::m && abs (z_of (at)) < 1.21f * u::m;
      };
      return inside (garden.parked->at) == inside (feet);
    }

    bool hot_room (displacement_t p) {
      return x_of (p) > 5.916f * u::m && x_of (p) < 9.106f * u::m &&
             z_of (p) < -2.686f * u::m && z_of (p) > -6.632f * u::m &&
             y_of (p) > -.22f * u::m && y_of (p) < 1.8f * u::m;
    }

    Affordance visit (A action,
                      Button button = Button::use,
                      unsigned slot = 0,
                      bool prompted = true) {
      return { .verb = Affordance::Verb::visit_riga,
               .button = button,
               .prompted = prompted,
               .refused = action == A::growing,
               .object = slot,
               .activity = action };
    }

    // Bring both ends into the same image, including a bed across a seam.
    HammockSite nearby_bed (RigaFrame posts,
                            bool kalna,
                            position_t feet,
                            plan_extent_t period) {
      posts.at = terrain::nearest_image (posts.at, feet, period);
      return hammock (posts, kalna);
    }

    bool near_seat (position_t here, position_t there, plan_extent_t period) {
      return (terrain::nearest_image (there, here, period) - here)
               .magnitude () < .44f * u::m;
    }
  }

  bool occupied (const Surroundings& around, position_t at) {
    for (const auto& peer : around.companions)
      if (peer.place_rest.kind != PlaceRest::Kind::none &&
          near_seat (at, peer.place_rest.seat, period_of (around)))
        return true;
    return false;
  }

  namespace {
    constexpr std::array bench_slots { 0.f * u::m, -.65f * u::m, .65f * u::m };
    position_t bench_at (const RigaFrame& room, unsigned slot) {
      return room.world (footrest + displacement (bench_slots[slot], {}, {}));
    }

    bool sauna_offer (Affordances& list,
                      const GameLogicState& logic,
                      const Surroundings& around,
                      displacement_t p) {
      const auto& play = logic.m_riga;
      const auto& stove = play.stove;
      const auto& camp = logic.m_camp;
      if (camp.resting) {
        if (!hot_room (p) || !camp.place_rest.fireside || play.pouring ||
            place_rest_load (camp, logic.m_total_time) < full ||
            seconds_between (logic.m_total_time, camp.steam_time) < 2.8f * u::s)
          return false;
        list.offer (
          visit (stove.ladles () ? A::pour : A::refill, Button::fire));
        return true;
      }
      if (hot_room (p)) {
        const auto& room = around.riga->fukusima->sauna;
        for (unsigned slot = 0; slot < bench_slots.size (); ++slot)
          if (!occupied (around, bench_at (room, slot))) {
            list.offer (visit (A::bathe, Button::use, slot));
            return true;
          }
        return false;
      }
      // The iron hatch opens into the lounge, on the dry side of the
      // partition. Lighting and feeding aren't possible through a wall.
      if ((p - firebox).magnitude () > 1.67f * u::m ||
          z_of (p) < -2.62f * u::m || y_of (p) > 1.3f * u::m)
        return false;
      const auto action = stove.can (SaunaAction::light)  ? A::light
                          : stove.can (SaunaAction::feed) ? A::feed
                                                          : A::split;
      if (action == A::split && !stove.can (SaunaAction::split))
        return false;
      list.offer (visit (action));
      list.offer (visit (action, Button::fire, 0, false));
      return true;
    }
  }

  HammockSite hammock (const RigaFrame& posts, bool kalna) {
    const auto foot =
      kalna ? Vec3 (-1.20f, 1.694f, -2.696f) : Vec3 (-3.61f, 1.81f, -.07f);
    const auto head =
      kalna ? Vec3 (1.287f, 1.621f, 2.693f) : Vec3 (3.61f, 1.81f, -.07f);
    const auto girth = (kalna ? .134f : .229f) * u::m;
    return { .strap = { posts.world (displacement (foot)),
                        posts.world (displacement (head)) },
             .girth = { girth, girth },
             .weave = kalna ? HammockSite::Weave::marigold
                            : HammockSite::Weave::merlot };
  }

  RigaFrame tomato_bed (const KalnaSite& plot, std::size_t i) {
    const auto& base = i ? plot.second_bed : plot.beds;
    const auto soil = i ? .461f * u::m : .49f * u::m;
    const auto yaw = (i ? .967f : -.481f) * u::rad;
    const auto axis = direction_value (base.forward) * libm::cos (yaw) +
                      direction_value (base.across ()) * libm::sin (yaw);
    return { .at = at_height (plan (base.at), y_of (base.at) + soil),
             .forward = unit_direction (axis) };
  }

  proportion_t pit_burn (const RigaPlay& play, play_time_t now) {
    return beacon_burn (play.pit.lit, play.pit.out, now);
  }

  void recognise_bed (CompanionSnapshot& peer,
                      const RigaSites& sites,
                      plan_extent_t period) {
    if (!peer.hung)
      return;
    const auto match = [&] (const RigaFrame& posts, bool kalna) {
      const auto bed =
        nearby_bed (posts, kalna, hammock_middle (peer.hammock), period);
      if (same_hammock_trees (bed, peer.hammock))
        peer.hammock.weave = bed.weave;
    };
    if (sites.fukusima)
      match (sites.fukusima->hammock, false);
    if (sites.kalna)
      match (sites.kalna->hammock, true);
  }

  void yield_seat (GameSession& session,
                   const RigaSites& sites,
                   plan_extent_t period,
                   std::span<const CompanionSnapshot> peers,
                   std::uint64_t player) {
    auto& camp = session.logic ().m_camp;
    if (!camp.resting)
      return;
    const auto here = camp.place_rest.seat;
    const auto same = [&] (position_t p) {
      return near_seat (here, p, period);
    };
    // Two simultaneous arrivals may have seen the same free spot.
    // Keep the earlier player ID, consistently with the other sauna.
    for (const auto& peer : peers) {
      if (peer.player >= player)
        continue;
      if (camp.guest_bed && peer.hung && peer.hammock_load > proportion_t {} &&
          near_seat (hammock_middle (*camp.guest_bed),
                     hammock_middle (peer.hammock),
                     period)) {
        get_up (session);
        return;
      }
      if (camp.place_rest.kind == PlaceRest::Kind::none ||
          peer.place_rest.kind == PlaceRest::Kind::none ||
          !same (peer.place_rest.seat))
        continue;
      if (sites.fukusima && session.logic ().m_riga.in_hot_room) {
        for (unsigned slot = 0; slot < bench_slots.size (); ++slot) {
          const auto seat = bench_at (sites.fukusima->sauna, slot);
          if (std::ranges::none_of (peers, [&] (const auto& other) {
                return other.place_rest.kind != PlaceRest::Kind::none &&
                       near_seat (seat, other.place_rest.seat, period);
              })) {
            camp.place_rest.seat = terrain::nearest_image (seat, here, period);
            return;
          }
        }
        get_up (session);
      } else if (sites.fukusima &&
                 same (treehouse_frame (*sites.fukusima).world (mattress))) {
        get_up (session);
      } else if (sites.kalna) {
        for (unsigned i = 0; i < yard::seat_count; ++i)
          if (same (yard::seat (*sites.kalna, i).at)) {
            get_up (session);
            return;
          }
      }
      return;
    }
  }

  static bool offer_at (Affordances& list,
                        const GameSession& session,
                        const Surroundings& around,
                        position_t feet) {
    const auto& logic = session.logic ();
    if (logic.m_riga.yard.pushing && logic.m_doing == Doing::on_foot ()) {
      list.offer (visit (A::park));
      return true;
    }
    if (!around.riga || logic.m_on_moon || logic.m_doing != Doing::on_foot () ||
        session.walker ().swimming () || around.cast_aim ||
        around.hammock_aim || around.hearth_aim || around.scoop_aim ||
        line_out (logic.m_fishing.line))
      return false;
    const auto& sites = *around.riga;
    const auto period = period_of (around);
    const auto& play = logic.m_riga;
    if (sites.fukusima &&
        sauna_offer (
          list, logic, around, sites.fukusima->sauna.local (feet, period)))
      return true;
    if (sites.hola && logic.m_camp.resting &&
        hola::resting_offer (list, logic, *sites.hola, period))
      return true;
    if (logic.m_camp.resting || logic.m_sand.active || play.yard.sliding)
      return false;
    if (play.water.gesture)
      return false;
    const auto gap = [&] (position_t p) {
      const auto to = terrain::nearest_image (p, feet, period) - feet;
      return (to - displacement (Vec3 (0, .72f, 0))).magnitude ();
    };
    if (sites.hola) {
      bool stove = false;
      for (unsigned i = 0; i < play.baths.size () && !stove; ++i) {
        const auto f = sites.hola->room (i);
        if (gap (f.world (hola::stones)) < 2.05f * u::m) {
          const auto& heat = play.baths[i].heater;
          list.offer (
            visit (heat.ladles () ? A::pour : A::refill, Button::use, i + 1));
          stove = true;
        }
      }
      // Beside the stones a bench is still in reach for a click.
      if (hola::offer (list, logic, around, *sites.hola, feet, period) || stove)
        return true;
    }
    const auto crop = [&] (unsigned i) {
      const auto care = play.beds[i].care ();
      return visit (care == garden::Care::harvest   ? A::harvest
                    : care == garden::Care::growing ? A::growing
                                                    : A::water,
                    Button::use,
                    i);
    };
    if (sites.kalna && !logic.m_fire_hose &&
        (play.water.carrying () ||
         sites.kalna->plot.local (feet, period).magnitude () < 75.f * u::m ||
         (play.water.hose == irrigation::Place::ground &&
          (terrain::nearest_image (play.water.grip.at, feet, period) - feet)
              .magnitude () < 2.f * u::m)) &&
        irrigation_play::offer (list, play, *sites.kalna, feet, period)) {
      // The first tap stands between both boxes. With empty hands,
      // prefer the nearer rim over its handle. Keep the tap in the list
      // so an explicit click on it still works. A hose keeps priority.
      if (!play.water.carrying () && irrigation_play::bed_tap (list.front ())) {
        const auto& k = *sites.kalna;
        auto nearest = gap (k.water.taps ()[0].handle);
        std::optional<unsigned> chosen;
        for (unsigned i = 0; i < play.beds.size (); ++i) {
          const auto bed = tomato_bed (k, i);
          if (gap (bed.at) >= 1.56f * u::m)
            continue;
          auto q = bed.local (feet, period);
          auto edge = bed.world (displacement (
            std::clamp (x_of (q), -tomato_half_width, tomato_half_width),
            {},
            std::clamp (z_of (q), -tomato_half_depth, tomato_half_depth)));
          if (auto d = gap (edge); d < nearest) {
            nearest = d;
            chosen = i;
          }
        }
        if (chosen)
          list.prefer (crop (*chosen));
      }
      return true;
    }
    // At the edge of two plots give the nearer plant priority. Distances
    // are to the surface or controls, never to the site's abstract centre.
    auto best = 100.f * u::m;
    std::optional<Affordance> chosen;
    const auto consider =
      [&] (Affordance action, meters_t distance, meters_t reach) {
        if (distance < reach && distance < best) {
          best = distance;
          chosen = action;
        }
      };
    const auto bed = [&] (const RigaFrame& posts, bool kalna) {
      const auto local = posts.local (feet, period);
      if (abs (y_of (local)) > .85f * u::m || local.magnitude () > 3.25f * u::m)
        return;
      const auto bed = nearby_bed (posts, kalna, feet, period);
      const auto mid = hammock_middle (bed);
      if (length (plan (mid) - plan (feet)) > 1.95f * u::m)
        return;
      for (const auto& peer : around.companions)
        if (peer.hung && peer.hammock_load > proportion_t {} &&
            (terrain::nearest_image (
               hammock_middle (peer.hammock), mid, period) -
             mid)
                .magnitude () < .08f * u::m)
          return;
      consider (visit (A::sleep, Button::use, kalna),
                hammock_distance (bed, feet),
                1.57f * u::m);
    };
    if (sites.fukusima) {
      const auto& f = *sites.fukusima;
      bed (f.hammock, false);
      if (gap (f.treehouse.at) < 5.f * u::m) {
        const auto room = treehouse_frame (f);
        const auto p = room.local (feet, period);
        if (y_of (p) > 2.18f * u::m && y_of (p) < 2.94f * u::m &&
            !occupied (around, room.world (mattress)))
          consider (visit (A::loft), gap (room.world (mattress)), 1.75f * u::m);
      }
      consider (visit (play.playing ? A::stop_record : A::start_record),
                gap (f.bus.world (mixer)),
                2.15f * u::m);
      consider (
        visit (play.pit.burning () ? A::douse_pit : A::light_pit, Button::fire),
        gap (f.fire.world (hearth)),
        2.4f * u::m);
      if (logic.m_canteen.state == Canteen::State::empty)
        consider (visit (A::tap), gap (f.bar.world (counter)), 2.2f * u::m);
    }
    if (sites.kalna &&
        (gap (sites.kalna->plot.at) < 70.f * u::m ||
         (play.yard.parked && gap (play.yard.parked->at) < 4.f * u::m))) {
      const auto& k = *sites.kalna;
      bed (k.hammock, true);
      const auto& garden = play.yard;
      for (unsigned i = 0; i < yard::seat_count; ++i) {
        const auto place = yard::seat (k, i);
        const auto p = place.local (feet, period);
        if (abs (y_of (p)) > .48f * u::m || occupied (around, place.at))
          continue;
        consider (visit (A::sit, Button::use, i),
                  gap (place.world (cushion)),
                  1.48f * u::m);
      }
      const auto step = yard::platform (k).local (feet, period);
      if (y_of (step) > .975f * u::m && y_of (step) < 1.59f * u::m &&
          x_of (step) < -.345f * u::m && x_of (step) > -1.87f * u::m &&
          abs (z_of (step) + 1.3f * u::m) < .96f * u::m)
        consider (visit (A::slide), .05f * u::m, 1.f * u::m);

      // Between the two posts under the deck, left of the ladder.
      const auto sill = k.playhouse.local (feet, period);
      if (abs (x_of (sill) + .35f * u::m) < .71f * u::m &&
          abs (y_of (sill)) < .61f * u::m &&
          abs (z_of (sill) - 1.28f * u::m) < .67f * u::m)
        consider (visit (A::sand, Button::use, 2), .01f * u::m, 1.f * u::m);
      const auto sandpit = sand::frame (k);
      const auto box = sandpit.local (feet, period);
      if (abs (x_of (box)) < 1.61f * u::m && abs (z_of (box)) < 1.55f * u::m &&
          abs (y_of (box)) < .61f * u::m) {
        auto scoop = visit (A::sand);
        scoop.button.reset ();
        consider (scoop, gap (sandpit.at), 2.2f * u::m);
      }

      for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
        const auto sill = yard::threshold (k, door);
        const auto p = sill.local (feet, period);
        const auto& leaf = garden.doors[door];
        if (abs (x_of (p)) > (door == yard::store ? 1.37f : .91f) * u::m ||
            abs (y_of (p)) > .66f * u::m || z_of (p) < -.96f * u::m ||
            z_of (p) > 1.77f * u::m ||
            !yard::clear (k, garden, door, feet, period))
          continue;
        consider (visit (leaf.open ? A::close : A::open, Button::use, door),
                  p.magnitude (),
                  2.01f * u::m);
      }
      if (can_reach_barrow (k, garden, feet, period)) {
        const auto wheel = yard::barrow (k, garden);
        const auto p = wheel.local (feet, period);
        if (z_of (p) < -.45f * u::m && z_of (p) > -2.13f * u::m &&
            abs (x_of (p)) < .77f * u::m && abs (y_of (p)) < .44f * u::m)
          consider (visit (A::lift), meters_t {}, 1.f * u::m);
      }
      for (unsigned i = 0; i < play.beds.size (); ++i) {
        if (gap (i ? k.second_bed.at : k.beds.at) > 2.2f * u::m)
          continue;
        consider (crop (i), gap (tomato_bed (k, i).at), 1.56f * u::m);
      }
    }
    if (chosen)
      list.offer (*chosen);
    if (chosen && chosen->activity == A::sand && !chosen->object)
      list.offer (visit (A::sand, Button::mount, 1));
    return chosen.has_value ();
  }

  bool offer (Affordances& list,
              const GameSession& session,
              const Surroundings& around) {
    return offer_at (list, session, around, session.walker ().position ());
  }

  void targets (const GameSession& session,
                const Surroundings& around,
                position_t eye,
                meters_t range,
                Pick pick) {
    if (!around.riga || session.logic ().m_camp.resting ||
        session.logic ().m_sand.active || session.logic ().m_riga.yard.sliding)
      return;
    const auto& sites = *around.riga;
    const auto period = period_of (around);
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, eye, period);
    };
    const auto& garden = session.logic ().m_riga.yard;
    if (sites.kalna && garden.pushing) {
      auto f = yard::barrow (*sites.kalna, garden);
      pick (near (f.world (cushion)),
            session.walker ().position (),
            .61f * u::m,
            visit (A::park));
      return;
    }
    const auto& play = session.logic ().m_riga;
    if (play.water.gesture)
      return;
    if (sites.kalna && !session.logic ().m_fire_hose)
      irrigation_play::targets (play, *sites.kalna, eye, range, period, pick);
    const auto add = [&] (position_t target,
                          position_t at,
                          meters_t radius,
                          std::optional<A> expected = {}) {
      target = near (target);
      if ((target - eye).magnitude () > range + radius)
        return;
      const auto stance = near (at);
      Affordances here;
      if (!offer_at (here, session, around, stance) ||
          here.front ().activity == A::irrigate ||
          (expected && here.front ().activity != *expected))
        return;
      // Give a click on the pit the same priority as the use key. A
      // second click while it catches must never put the fire back out.
      // Once the pan is on, it owns this hit and its timed actions.
      const auto& logic = session.logic ();
      if (here.front ().activity == A::douse_pit) {
        const auto& pan = logic.m_camp.pan;
        if (pan.on && (near (pan.place) - target).magnitude () < radius)
          return;
        if (!pan.on && food_for_pan (logic)) {
          const bool hot = pit_burn (play, logic.m_total_time) > .5f * full;
          pick (target,
                stance,
                radius,
                cooking_offer (hot ? Supper::fry : Supper::none));
          return;
        }
      }
      pick (target, stance, radius, here.front ());
    };
    if (sites.hola) {
      for (unsigned i = 0; i < play.baths.size (); ++i) {
        const auto f = sites.hola->room (i);
        if (f.local (session.walker ().position (), period).magnitude () <
            3.6f * u::m)
          add (f.world (hola::stones), f.at, .54f * u::m);
      }
      hola::targets (session, around, *sites.hola, eye, range, period, pick);
    }
    const auto fabric = [&] (const RigaFrame& posts, bool kalna) {
      if ((near (posts.at) - eye).magnitude () > range + 4.f * u::m)
        return;
      const auto bed = hammock (posts, kalna);
      const auto side = hammock_across (bed);
      const auto to = session.walker ().position () - near (posts.at);
      const auto sign = dot (side, to) < meters_t {} ? -1.f : 1.f;
      const auto stand = posts.at + quantity_cast<isq::position_vector> (
                                      along (side, sign * .84f * u::m));
      const auto shape = hammock_outline (bed);
      for (std::size_t i = 2; i < shape.cloth.size (); i += 4)
        add (shape.cloth[i][1], stand, .44f * u::m);
    };
    if (sites.fukusima) {
      const auto& f = *sites.fukusima;
      const auto here = f.sauna.local (session.walker ().position (), period);
      // The roof is opaque until the walker enters. Don't steal a click
      // on it from the route planner with a fixture hidden beneath.
      if (x_of (here) > -3.48f * u::m && x_of (here) < 12.76f * u::m &&
          z_of (here) < meters_t {} && z_of (here) > -6.63f * u::m) {
        add (f.sauna.world (firebox),
             f.sauna.world (displacement (Vec3 (6.82f, .18f, -1.35f))),
             .46f * u::m);
        add (f.sauna.world (seat),
             f.sauna.world (displacement (Vec3 (8.18f, .18f, -3.63f))),
             .86f * u::m);
      }
      fabric (f.hammock, false);
      if ((near (f.treehouse.at) - eye).magnitude () < range + 4.f * u::m) {
        const auto room = treehouse_frame (f);
        const auto p = room.local (session.walker ().position (), period);
        if (y_of (p) > 1.9f * u::m && p.magnitude () < 5.f * u::m)
          add (room.world (mattress),
               room.world (displacement (Vec3 (-.792f, 2.329f, -1.25f))),
               .67f * u::m);
      }
      const auto deck = f.bus.world (displacement (Vec3 (-1.88f, .14f, 0)));
      add (f.bus.world (mixer), deck, .66f * u::m);
      for (int side : { -1, 1 })
        add (f.bus.world (displacement (Vec3 (-.37f, 1.33f, 1.745f * side))),
             deck,
             .72f * u::m);
      add (f.bar.world (counter),
           f.bar.world (displacement (Vec3 (.6f, 0, 3.32f))),
           .78f * u::m);
      add (f.fire.world (hearth),
           f.fire.world (displacement (Vec3 (0, 0, 1.32f))),
           .69f * u::m);
    }
    if (sites.kalna &&
        ((near (sites.kalna->plot.at) - eye).magnitude () <
           range + 70.f * u::m ||
         (garden.parked && (near (garden.parked->at) - eye).magnitude () <
                             range + 2.f * u::m))) {
      const auto& k = *sites.kalna;
      fabric (k.hammock, true);
      for (unsigned i = 0; i < yard::seat_count; ++i) {
        const auto chair = yard::seat (k, i);
        const auto offset = (i == 3 || i == 4 ? .42f : .82f) * u::m;
        add (chair.world (cushion),
             chair.world (displacement ({}, {}, offset)),
             .49f * u::m,
             A::sit);
      }
      const auto& desk = yard::platform (k);
      const auto lip =
        desk.world (displacement (Vec3 (-1.145f, 1.249f, -1.30f)));
      if ((near (lip) - eye).magnitude () < range + 4.f * u::m)
        for (int i = 0; i <= 6; ++i) {
          const auto x = (-.59f + .41f * i) * u::m;
          add (
            desk.world (displacement (x, yard::slide_height (x), -1.3f * u::m)),
            lip,
            .385f * u::m,
            A::slide);
        }
      add (k.playhouse.world (displacement (Vec3 (-.35f, .34f, 1.23f))),
           k.playhouse.world (displacement (Vec3 (-.35f, 0, 1.42f))),
           .33f * u::m,
           A::sand);
      const auto tray = sand::frame (k);
      if ((near (tray.at) - eye).magnitude () < range + 2.f * u::m) {
        const auto stand = tray.world (displacement (Vec3 (0, 0, 1.33f)));
        // The saddle, handles and bucket are smaller, higher targets than
        // the sand bed. Use the actual moving linkage even when parked.
        Affordances here;
        const auto stance = near (stand);
        if (offer_at (here, session, around, stance)) {
          const auto ride = here.for_button (Button::mount);
          if (ride && ride->activity == A::sand) {
            const auto links =
              sand::detail::targets (session.logic ().m_sand, k);
            for (std::size_t i = 0; i < links.size (); ++i)
              pick (near (links[i]),
                    stance,
                    (i == 3 ? .165f : .235f) * u::m,
                    *ride);
          }
        }
        for (int x : { -1, 0, 1 })
          for (int z : { -1, 0, 1 })
            add (tray.world (displacement (Vec3 (x * .68f, .12f, z * .56f))),
                 stand,
                 .40f * u::m,
                 A::sand);
      }
      for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
        const auto sill = yard::threshold (k, door);
        if ((near (sill.at) - eye).magnitude () > range + 3.f * u::m)
          continue;
        const auto p = sill.local (session.walker ().position (), period);
        const auto open = garden.doors[door].open;
        const auto stance = sill.world (displacement (
          {}, {}, (z_of (p) < meters_t {} ? -.52f : 1.49f) * u::m));
        if (door == yard::store) {
          for (int n : { 0, 1 }) {
            const auto leaf = yard::leaf (k, garden, n);
            add (leaf.world (displacement (Vec3 (0, 1.13f, n ? .59f : -.59f))),
                 stance,
                 .72f * u::m,
                 open ? A::close : A::open);
          }
        } else {
          const auto leaf =
            yard::leaf (k, garden, door == yard::tunnel ? 2 : 3);
          add (leaf.world (displacement (
                 Vec3 (0, .98f, door == yard::tunnel ? .5f : -.46f))),
               stance,
               .57f * u::m,
               open ? A::close : A::open);
        }
      }
      if (can_reach_barrow (k, garden, session.walker ().position (), period)) {
        const auto wheel = yard::barrow (k, garden);
        const auto driver = wheel.world (displacement ({}, {}, -yard::stance));
        add (wheel.world (cushion), driver, .57f * u::m, A::lift);
        add (yard::handles (wheel, garden).at, driver, .39f * u::m, A::lift);
      }
      for (std::size_t i = 0; i < session.logic ().m_riga.beds.size (); ++i) {
        const auto& foot = i ? k.second_bed : k.beds;
        if ((near (foot.at) - eye).magnitude () > range + 1.f * u::m)
          continue;
        const auto bed = tomato_bed (k, i);
        add (bed.world (displacement (Vec3 (0, .28f, 0))),
             bed.world (displacement (
               meters_t {}, y_of (foot.at) - y_of (bed.at), .98f * u::m)),
             .64f * u::m);
      }
    }
  }

  void perform (GameSession& session,
                const Surroundings& around,
                const Affordance& a) {
    Affordances here;
    if (!offer (here, session, around) || !here.matching (a))
      return;
    auto& logic = session.logic ();
    auto& play = logic.m_riga;
    auto& camp = logic.m_camp;
    auto& stove = play.stove;
    const auto now = logic.m_total_time;
    const auto& sites = *around.riga;
    const auto period = period_of (around);
    const auto feet = session.walker ().position ();
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, feet, period);
    };
    if (hola::owns (a.activity)) {
      hola::perform (session, around, *sites.hola, a, feet, period);
      return;
    }
    switch (a.activity) {
    case A::sleep:
      lie_down (
        session,
        nearby_bed (a.object ? sites.kalna->hammock : sites.fukusima->hammock,
                    a.object != 0,
                    feet,
                    period));
      break;
    case A::loft: {
      const auto room = treehouse_frame (*sites.fukusima);
      rest_shelter (session,
                    { .seat = near (room.world (mattress)),
                      .forward = room.across (),
                      .return_spot = feet });
      break;
    }
    case A::sit: {
      const auto chair = yard::seat (*sites.kalna, a.object);
      sit_bench (session,
                 { .seat = near (chair.at),
                   .forward = chair.forward,
                   .return_spot = feet });
      break;
    }
    case A::slide:
      yard::start_slide (session, *sites.kalna, period);
      break;
    case A::open:
    case A::close:
      play.yard.doors[a.object].open = a.activity == A::open;
      break;
    case A::lift:
      yard::take (session, *sites.kalna, period);
      break;
    case A::park:
      yard::park (play.yard);
      break;
    case A::irrigate:
      irrigation_play::perform (play, *sites.kalna, a, feet, period);
      break;
    case A::sand:
      if (a.object == 2) {
        country::enter (logic.m_sand);
        logic.m_sand.country.age = -1.6f * u::s;
      } else if (a.object)
        sand::mount (logic.m_sand);
      else
        sand::begin (logic.m_sand);
      break;
    case A::bathe:
      camp.hot_stones = near (sites.fukusima->sauna.world (stones));
      sit_bench (session,
                 { .seat = near (bench_at (sites.fukusima->sauna, a.object)),
                   .forward = sites.fukusima->sauna.forward,
                   .return_spot = feet,
                   .fireside = true });
      break;
    case A::light:
      stove.apply (SaunaAction::light);
      play.loaded = now;
      break;
    case A::feed:
      stove.apply (SaunaAction::feed);
      play.loaded = now;
      break;
    case A::split:
      stove.apply (SaunaAction::split);
      play.split = now;
      break;
    case A::pour:
      if (a.object) {
        auto& bath = play.baths[a.object - 1];
        auto& heat = bath.heater;
        // On the first visit or after the fire dies, start with a
        // fresh charge. Rapid ladles still cool the stones normally.
        if (!heat.burning () && heat.stones <= sauna_celsius (100.f)) {
          heat = Sauna {};
          heat.apply (SaunaAction::light);
          heat.advance (60.f * u::s);
        }
        if (heat.apply (SaunaAction::pour))
          bath.poured = now;
        break;
      }
      // Reuse the fireside arm and stream, but the water belongs to
      // the bucket. Standing up before release saves the ladle.
      camp.steam_contact.reset ();
      camp.steam_time = now;
      play.pouring = true;
      break;
    case A::refill:
      (a.object ? play.baths[a.object - 1].heater : stove)
        .apply (SaunaAction::refill);
      break;
    case A::start_record:
    case A::stop_record:
      play.playing = a.activity == A::start_record;
      play.downbeat = now;
      break;
    case A::light_pit:
      play.pit.lit = now;
      break;
    case A::douse_pit:
      play.pit.out = now;
      break;
    case A::tap: {
      auto& bottle = logic.m_canteen;
      bottle.state = Canteen::State::filtered;
      bottle.source = Waters::running;
      bottle.filter_progress = full;
      break;
    }
    case A::water:
      play.beds[a.object].tend (garden::Care::water, now);
      break;
    case A::harvest:
      if (play.beds[a.object].tend (garden::Care::harvest, now))
        logic.m_body.eat (.32f * full);
      break;
    case A::growing:
    default:
      break;
    }
  }

  void step (GameSession& session, const Surroundings& around, seconds_t dt) {
    auto& logic = session.logic ();
    auto& play = logic.m_riga;
    play.in_hot_room = false;
    if (!around.riga || logic.m_on_moon)
      return;
    const auto elapsed = dt * logic.m_day_haste.numerical_value_in (one);
    if (around.riga->hola) {
      for (auto& bath : play.baths)
        bath.heater.advance (elapsed);
      hola::step (play, logic.m_total_time);
    }
    if (const auto& f = around.riga->fukusima) {
      const auto& camp = logic.m_camp;
      play.in_hot_room = logic.m_doing == Doing::on_foot () &&
                         hot_room (f->sauna.local (
                           session.walker ().position (), period_of (around)));
      play.stove.advance (elapsed);
      if (play.pouring) {
        const auto since =
          seconds_between (logic.m_total_time, camp.steam_time);
        if (!camp.resting &&
            seconds_between (camp.rest_time, camp.steam_time) < pour_release)
          play.pouring = false;
        else if (since >= pour_release + pour_flight) {
          play.pouring = false;
          if (play.stove.apply (SaunaAction::pour))
            play.poured = logic.m_total_time;
        }
      }
    }
    if (around.riga->kalna)
      for (auto& bed : play.beds) {
        if (logic.m_weather.rain > .45f * scale_factor[one])
          bed.wet (garden::CropBed::dose);
        bed.grow (elapsed);
      }
  }

  std::string
  label (const RigaPlay& play, const Affordance& a, play_time_t now) {
    const auto temperature = [&] {
      const auto t = sauna_degrees (play.stove.bench);
      return "  ·  " + std::to_string (std::lround (t)) + " °C";
    };
    switch (a.activity) {
    case A::sleep:
      return "Sleep in the hammock";
    case A::loft:
      return "Sleep in the treehouse";
    case A::sit:
      return a.object == 0   ? "Sit in the garden"
             : a.object <= 2 ? "Sit at the picnic table"
             : a.object <= 4 ? "Sit in the red chair"
                             : "Sit by the greenhouse";
    case A::slide:
      return "Ride the slide";
    case A::open:
    case A::close: {
      const auto thing = a.object == yard::store    ? "the container doors"
                         : a.object == yard::tunnel ? "the greenhouse"
                                                    : "the outhouse";
      return std::string (a.activity == A::open ? "Open " : "Close ") + thing;
    }
    case A::lift:
      return "Take the wheelbarrow";
    case A::park:
      return platform::touch_controls ()
               ? "Park the wheelbarrow"
               : "Park the wheelbarrow  ·  W/S roll, A/D steer";
    case A::irrigate:
      return irrigation_play::label (play, a);
    case A::sand:
      if (a.object == 2)
        return "The Little Country";
      return a.object ? "Ride the digger" : "Scoop sand";
    case A::light:
      return "Light the sauna";
    case A::feed:
      return "Add a log" + temperature ();
    case A::split:
      return "Split firewood" + temperature ();
    case A::bathe:
      return "Sit on the sauna bench" + temperature ();
    case A::pour:
      if (a.object)
        return "Throw water on stones";
      return (play.stove.stones <= sauna_celsius (100.f)
                ? "Pour on cold stones"
                : "Throw water on stones") +
             temperature () +
             (platform::touch_controls () ? "" : "  (W to wait, E to stand)");
    case A::refill:
      return "Refill the sauna bucket";
    case A::start_record:
      return "Start the DJ set";
    case A::stop_record:
      return "Stop the DJ set";
    case A::light_pit:
      return "Light the fire pit";
    case A::douse_pit:
      return "Put out the fire pit";
    case A::tap:
      return "Fill the canteen at the bar";
    case A::water:
      return seconds_between (now, play.beds[a.object].picked) < 3.f * u::s
               ? "Tomatoes eaten  ·  Water the vines"
               : "Water the tomatoes";
    case A::growing:
      return "Tomatoes ripening  ·  " +
             std::to_string (static_cast<int> (
               play.beds[a.object].ripe.numerical_value_in (one) * 100)) +
             "%";
    case A::harvest:
      return "Pick and eat a tomato";
    default:
      return hola::label (play, a, now);
    }
  }
}
