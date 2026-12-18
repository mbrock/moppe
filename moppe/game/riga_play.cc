#include <moppe/game/riga_play.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/fishing.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/game/riga_walk.hh>
#include <moppe/game/surroundings.hh>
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

    bool occupied (const Surroundings& around, position_t at) {
      for (const auto& peer : around.companions)
        if (peer.place_rest.kind != PlaceRest::Kind::none &&
            near_seat (at, peer.place_rest.seat, period_of (around)))
          return true;
      return false;
    }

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
      } else if ((sites.kalna && same (sites.kalna->bench.at)) ||
                 (sites.fukusima &&
                  same (treehouse_frame (*sites.fukusima).world (mattress))))
        get_up (session);
      return;
    }
  }

  static bool offer_at (Affordances& list,
                        const GameSession& session,
                        const Surroundings& around,
                        position_t feet) {
    const auto& logic = session.logic ();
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
    if (logic.m_camp.resting)
      return false;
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
    const auto gap = [&] (position_t p) {
      const auto to = terrain::nearest_image (p, feet, period) - feet;
      return (to - displacement (Vec3 (0, .72f, 0))).magnitude ();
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
    if (sites.kalna) {
      const auto& k = *sites.kalna;
      bed (k.hammock, true);
      if (!occupied (around, k.bench.at))
        consider (visit (A::sit), gap (k.bench.world (cushion)), 1.48f * u::m);
      for (unsigned i = 0; i < play.beds.size (); ++i) {
        const auto& plot = play.beds[i];
        if (gap (i ? k.second_bed.at : k.beds.at) > 2.2f * u::m)
          continue;
        const auto activity = plot.ripe >= full ? A::harvest
                              : plot.watered    ? A::growing
                                                : A::water;
        consider (visit (activity, Button::use, i),
                  gap (tomato_bed (k, i).at),
                  1.56f * u::m);
      }
    }
    if (chosen)
      list.offer (*chosen);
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
    if (!around.riga || session.logic ().m_camp.resting)
      return;
    const auto& sites = *around.riga;
    const auto period = period_of (around);
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, eye, period);
    };
    const auto add = [&] (position_t target, position_t at, meters_t radius) {
      target = near (target);
      if ((target - eye).magnitude () > range + radius)
        return;
      const auto stance = near (at);
      Affordances here;
      if (offer_at (here, session, around, stance))
        pick (target, stance, radius, here.front ());
    };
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
    if (sites.kalna) {
      const auto& k = *sites.kalna;
      fabric (k.hammock, true);
      add (k.bench.world (cushion),
           k.bench.world (displacement (Vec3 (1, 0, 0))),
           .61f * u::m);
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
    case A::sit:
      sit_bench (session,
                 { .seat = near (sites.kalna->bench.at),
                   .forward = sites.kalna->bench.across (),
                   .return_spot = feet });
      break;
    case A::bathe:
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
      // Reuse the fireside arm and stream, but the water belongs to
      // the bucket. Standing up before release saves the ladle.
      camp.steam_contact.reset ();
      camp.steam_time = now;
      camp.hot_stones = near (sites.fukusima->sauna.world (stones));
      play.pouring = true;
      break;
    case A::refill:
      stove.apply (SaunaAction::refill);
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
      bottle.note = Canteen::Note::filtered_ready;
      bottle.note_time = now;
      break;
    }
    case A::water:
      play.beds[a.object].watered = true;
      play.beds[a.object].watering = now;
      break;
    case A::harvest:
      play.beds[a.object] = { .ripe = .12f * full, .picked = now };
      logic.m_body.eat (.32f * full);
      break;
    case A::growing:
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
        if (bed.ripe >= full)
          continue;
        if (logic.m_weather.rain > .45f * scale_factor[one])
          bed.watered = true;
        if (bed.watered) {
          const auto growth = scalar_value (elapsed / (90.f * u::s));
          bed.ripe = std::min (full, bed.ripe + growth * full);
        }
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
      return "Sit in the garden";
    case A::light:
      return "Light the sauna";
    case A::feed:
      return "Add a log" + temperature ();
    case A::split:
      return "Split firewood" + temperature ();
    case A::bathe:
      return "Sit on the sauna bench" + temperature ();
    case A::pour:
      return "Throw water on the stones" + temperature () +
             "  (W to pass time, E to stand)";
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
    }
    return {};
  }
}
