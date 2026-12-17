#include <moppe/environment.hh>
#include <moppe/game/bastu_loft_model.hh>
#include <moppe/game/game.hh>
#include <moppe/game/sauna_dolly.hh>
#include <moppe/game/sauna_fx.hh>
#include <moppe/game/sauna_ladder.hh>
#include <moppe/game/sauna_peers.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/surroundings.hh>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace moppe::game {
  namespace sauna_trip {
    namespace at = sauna_layout;
    constexpr auto mm = .001f * u::m;

    std::optional<meters_t> seat_x (const SaunaSite& hut,
                                    plan_extent_t period,
                                    const Companionship& company,
                                    std::optional<position_t> sitting = {}) {
      return sauna_bench_x (hut,
                            period,
                            company.snapshots (),
                            company.link ? company.link->player () : 0,
                            sitting);
    }

    position_t seat_at (const SaunaSite& hut,
                        meters_t x,
                        position_t near,
                        plan_extent_t period) {
      const auto step =
        displacement (x, at::seat_height - at::step_height, z_of (at::bench));
      return terrain::nearest_image (hut.world (step), near, period);
    }

    // An arrival gives way to any sitter. If two visitors reached
    // the same chair before either pose arrived, only the lower ID stays.
    bool chair_taken (position_t here,
                      plan_extent_t period,
                      std::span<const CompanionSnapshot> peers,
                      std::uint64_t seated = 0) {
      for (const auto& peer : peers) {
        if (peer.place_rest.kind == PlaceRest::Kind::none ||
            (seated && peer.player >= seated))
          continue;
        const auto there =
          terrain::nearest_image (peer.place_rest.seat, here, period);
        if ((there - here).magnitude () < .48f * u::m)
          return true;
      }
      return false;
    }

    // A view need not rotate the physical door or the walker.
    displacement_t oriented (const SaunaSite& hut, displacement_t d) {
      const auto& f = direction_value (hut.forward);
      return displacement (x_of (d) * f[2] + z_of (d) * f[0],
                           y_of (d),
                           z_of (d) * f[2] - x_of (d) * f[0]);
    }

    bool within (displacement_t p) {
      return x_of (p) > -at::half_width && x_of (p) < at::east &&
             abs (z_of (p)) < at::half_depth && y_of (p) > -400 * mm &&
             y_of (p) < 2250 * mm;
    }

    // Follow the same capsule and stride as ordinary point controls. Brake
    // before each bend so the traveller can line up with the narrow door.
    bool walk (Walker& walker,
               InputFrame& input,
               displacement_t to,
               seconds_t dt,
               bool turn_only = false) {
      const auto flat = displacement (x_of (to), 0 * mm, z_of (to));
      const auto distance = flat.magnitude ();
      if (distance < 75 * mm)
        return true;
      const auto angle = -yaw_between (walker.heading (), direction_of (flat));
      const auto limit = (3.4f * u::rad / u::s) * dt;
      walker.turn_by (std::clamp (angle, -limit, limit));
      if (turn_only)
        return abs (angle) < .02f * u::rad;
      if (abs (angle) < .43f * u::rad)
        input.drive = std::clamp (meters_value (distance) * 2.4f, .18f, .87f) *
                      control_signal[one];
      return false;
    }
  }

  void MoppeGame::visit_sauna (bool film) {
    using namespace sauna_trip;
    if (!m_places.sauna)
      return;
    if (logic ().m_on_moon)
      return_to_earth ();
    auto& room = logic ().m_sauna;
    m_point.cancel_route ();
    m_point.target.reset ();
    m_point.pan = {};
    m_live_input.clear ();
    session ().clear_controls ();
    auto& camp = logic ().m_camp;
    camp.resting = false;
    camp.place_rest = {};
    camp.rest_progress = {};
    camp.rest_time = play_time (-100.);
    const Sauna previous = room.heat;
    room = {};
    room.heat = previous;
    room.door = (previous.door_open ? 1.f : 0.f) * proportion[one];
    room.entry = (previous.entry_open ? 1.f : 0.f) * proportion[one];
    m_places.sauna_doors (
      m_trunk_field, !previous.entry_open, !previous.door_open);
    room.visit = {};
    room.cold = film && environment ("MOPPE_SAUNA_COLD");
    room.profile = film && environment ("MOPPE_SAUNA_PROFILE");
    room.film = film;
    room.visit_porch = film && environment ("MOPPE_SAUNA_COOL");
    if (const auto* loft = film ? environment ("MOPPE_SAUNA_LOFT") : nullptr) {
      room.visit_loft = true;
      room.skip_bath = std::string_view (loft) == "only";
    }
    const auto& site = *m_places.sauna;
    const auto reach =
      std::max (0 * mm, std::min (site.landing - 500 * mm, 3750 * mm));
    const auto start = site.world (
      displacement (at::landing_x, 25 * mm, at::deck_end - 250 * mm + reach));
    session ().set_mode (Doing::on_foot ());
    session ().walker ().spawn (start, -site.forward);
    session ().settle_camera (surface ());
    m_teleport_cut = true;
    room.intent = SaunaIntent::none;
    room.seated = false;
    room.view = 1.f * proportion[one];
    room.inside = {};
    if (film) {
      if (const auto* cool = environment ("MOPPE_SAUNA_COOL"); cool) {
        const std::string_view side (cool);
        if (side == "only" || side == "left" || side == "right") {
          room.beat = SaunaRoom::Beat::cooling;
          choose_sauna (side == "right" ? SaunaIntent::right_seat
                                        : SaunaIntent::left_seat);
        }
      }
      // The first take comes back to a real fire laid a game half-hour
      // earlier. The "cold" take keeps the starter charge unlit.
      if (!room.cold) {
        room.heat.apply (SaunaAction::light);
        room.heat.advance (53.f * u::s);
      }
    }
  }

  std::optional<MoppeGame::PointTarget> MoppeGame::sauna_target (
    position_t eye, direction_t ray, meters_t depth) const {
    using namespace sauna_trip;
    const auto& room = logic ().m_sauna;
    if (!m_places.sauna || room.busy () || logic ().m_on_moon)
      return {};
    auto site = *m_places.sauna;
    const auto period = places_period ();
    const auto p = site.local (session ().walker ().position (), period);
    if (p.magnitude () > 15.f * u::m || y_of (p) > 2500 * mm ||
        y_of (p) < -900 * mm)
      return {};
    site.at = terrain::nearest_image (site.at, eye, period);
    const auto here = site.local (eye, period);
    const auto& f = direction_value (site.forward);
    const auto& r = direction_value (ray);
    const Vec3 v (r[0] * f[2] - r[2] * f[0], r[1], r[2] * f[2] + r[0] * f[0]);
    std::optional<PointTarget> found;
    auto nearest = depth + 75 * mm;
    const auto pick = [&] (SaunaOffer::Fixture fixture,
                           displacement_t at,
                           int x,
                           int y,
                           int z,
                           int w,
                           int h,
                           int d) {
      // Intersect in the room's basis. Looking down, the top rail of
      // the bench must yield to the small bucket sitting in front of it.
      const auto q = here - displacement (x * mm, y * mm, z * mm);
      const meters_t origin[] = { x_of (q), y_of (q), z_of (q) };
      const meters_t half[] = { w * mm, h * mm, d * mm };
      auto near = 0 * mm, far = nearest;
      for (int i = 0; i < 3; ++i) {
        if (std::abs (v[i]) < .00001f) {
          if (abs (origin[i]) > half[i])
            return;
          continue;
        }
        const auto a = (-half[i] - origin[i]) / v[i];
        const auto b = (half[i] - origin[i]) / v[i];
        near = std::max (near, std::min (a, b));
        far = std::min (far, std::max (a, b));
        if (near >= far)
          return;
      }
      const auto offer =
        sauna_offer (fixture, room.heat, room.area, room.seated);
      if (!offer.count)
        return;
      nearest = near;
      found = PointTarget { site.world (at), offer };
    };
    if (room.area == SaunaArea::loft) {
      pick (
        SaunaOffer::stairs, sauna_ladder::top, 2340, 2710, -405, 412, 524, 513);
      for (int i = 0; i < 2; ++i) {
        const auto centre = displacement (i ? bastu_loft_model::right_bed
                                            : bastu_loft_model::left_bed);
        pick (i ? SaunaOffer::futon_right : SaunaOffer::futon_left,
              centre,
              i ? -170 : -1430,
              2640,
              -340,
              530,
              315,
              1030);
      }
      return found;
    }
    if (room.area == SaunaArea::hot || room.area == SaunaArea::lobby) {
      pick (
        SaunaOffer::partition, at::inner_sill, 2350, 979, 1000, 190, 1000, 536);
    }
    if (room.area == SaunaArea::hot) {
      // Follow both steps. One tall box around the whole bench would
      // intercept the ray before it reached the bucket on the lower step.
      pick (SaunaOffer::bench, at::bench, -710, 464, -1350, 1550, 462, 340);
      pick (SaunaOffer::bench, at::bench, -710, 231, -700, 1550, 229, 311);
      pick (SaunaOffer::bench, at::bench, -710, 1260, -1690, 1550, 230, 160);
      pick (SaunaOffer::stove, at::stones, 1690, 580, -1120, 515, 580, 595);
      pick (SaunaOffer::stove, at::stones, 1940, 325, 210, 235, 380, 345);
      pick (SaunaOffer::pail, at::dipper, 413, 657, -700, 312, 192, 230);
    } else if (room.area == SaunaArea::lobby) {
      pick (SaunaOffer::stairs,
            sauna_ladder::bottom,
            2820,
            1280,
            -405,
            454,
            1280,
            395);
      pick (room.pack.hanging () ? SaunaOffer::bag : SaunaOffer::rack,
            SaunaPack::hook (std::max (0, room.pack.peg)),
            4240,
            1390,
            790,
            186,
            414,
            876);
      pick (SaunaOffer::sill, at::threshold, 3380, 265, 1930, 558, 320, 355);
    } else {
      for (unsigned i = 0; i < sauna_chairs ().size (); ++i) {
        const auto& seat = sauna_chairs ()[i].cushion;
        pick (i ? SaunaOffer::right : SaunaOffer::left,
              seat,
              int (std::lround (meters_value (x_of (seat)) * 1000)),
              647,
              int (std::lround (meters_value (z_of (seat)) * 1000)),
              404,
              582,
              432);
      }
      pick (SaunaOffer::sill, at::handle, 3380, 1000, 1930, 555, 1050, 142);
      pick (SaunaOffer::block, at::block, -540, 260, 2570, 244, 282, 244);
      pick (SaunaOffer::block, at::stack, -1420, 390, 2180, 615, 400, 290);
    }
    if (room.heat.entry_open)
      pick (SaunaOffer::sill,
            at::threshold,
            3920,
            room.under_roof ? 195 : 990,
            2410,
            170,
            room.under_roof ? 220 : 1000,
            550);
    return found;
  }

  bool MoppeGame::sauna_seat (bool sit) {
    auto& room = logic ().m_sauna;
    if (!sit) {
      if (!room.seated)
        return false;
      get_up (session ());
      room.seated = logic ().m_camp.resting;
      if (!room.seated)
        room.on_porch = false;
      return !room.seated;
    }
    if (!m_places.sauna || !room.under_roof || logic ().m_camp.resting)
      return false;
    const auto& site = *m_places.sauna;
    const auto p = session ().walker ().position ();
    const auto x = sauna_trip::seat_x (site, places_period (), m_company);
    if (!x)
      return false;
    sit_bench (session (),
               { .seat = sauna_trip::seat_at (site, *x, p, places_period ()),
                 .forward = site.forward,
                 .return_spot = p,
                 .transfer = PlaceRest::Transfer::ledge });
    room.seated = true;
    return true;
  }

  bool MoppeGame::tend_sauna (SaunaAction a) {
    auto& room = logic ().m_sauna;
    if (!m_company.tend_sauna (room.heat, a))
      return false;
    room.cue (a);
    return true;
  }

  bool MoppeGame::choose_sauna (SaunaIntent choice) {
    using enum SaunaIntent;
    auto& room = logic ().m_sauna;
    if (!m_places.sauna || room.busy () || choice == none ||
        logic ().m_doing != Doing::on_foot () || logic ().m_on_moon)
      return false;
    if ((choice == climb_up || choice == climb_down) &&
        m_company.sauna_cast.ladder_busy ()) {
      m_company.notice ("The ladder is in use");
      return false;
    }
    if (choice == rise)
      return sauna_seat (false);
    if (logic ().m_camp.resting)
      return false;
    const auto& site = *m_places.sauna;
    const auto local =
      site.local (session ().walker ().position (), places_period ());
    if (local.magnitude () > 15.f * u::m)
      return false;
    m_point.cancel_route ();
    m_point.target.reset ();
    room.intent = choice;
    room.approach = {};
    room.waypoint = 0;
    return true;
  }

  bool
  MoppeGame::sauna_walk (InputFrame& input, seconds_t dt, displacement_t p) {
    using namespace sauna_trip;
    using enum SaunaIntent;
    auto& room = logic ().m_sauna;
    if (room.intent == none)
      return false;
    const auto& site = *m_places.sauna;
    auto& walker = session ().walker ();
    const auto intent = room.intent;
    const bool hearth =
      intent == light || intent == feed || intent == draw || intent == bank;
    room.approach += dt;
    if (room.approach > 14.f * u::s || logic ().m_camp.resting ||
        abs (input.drive) + abs (input.turn) > .14f * control_signal[one] ||
        input.boost > .1f * proportion[one] || input.toggle_mount) {
      room.intent = none;
      return false;
    }
    input = {};
    const auto head = [&] (displacement_t to, bool turn = false) {
      const auto reached =
        walk (walker, input, oriented (site, to - p), dt, turn);
      if (!turn && !reached)
        room.destination = to;
      return reached;
    };
    auto& mark = room.waypoint;
    const bool visit_chair = intent == left_seat || intent == right_seat;
    const bool outside = intent == enter || intent == split ||
                         ((intent == open || intent == close) && !within (p));
    if (outside && mark == 0) {
      // Follow the centreline of the jetty to its landward end. There
      // is room on the porch for the turn past the chopping block.
      const auto turn = displacement (at::landing_x, 0 * mm, 3110 * mm);
      if (z_of (p) > 3250 * mm || x_of (p) < 225 * mm) {
        if (!head (turn))
          return true;
      }
      ++mark;
    }
    if (intent == climb_up || intent == climb_down) {
      const auto rising = intent == climb_up;
      const auto here = rising ? sauna_ladder::bottom : sauna_ladder::top;
      if (mark == 0) {
        if (!head (here))
          return true;
        ++mark;
      }
      if (!head (here + displacement (-1200 * mm, 0 * mm, 0 * mm), true))
        return true;
      // Someone may have taken the ladder while we were walking to it.
      if (m_company.sauna_cast.ladder_busy ()) {
        m_company.notice ("The ladder is in use");
        room.intent = none;
        return false;
      }
      room.climb (rising);
    } else if (intent == hang_pack || intent == fetch_pack) {
      const auto peg =
        intent == hang_pack ? m_company.sauna_cast.free_peg () : room.pack.peg;
      if (peg >= 0) {
        if (!head (SaunaPack::stance (peg)) ||
            !head (displacement (4280 * mm, 0 * mm, z_of (p)), true))
          return true;
        if (intent == hang_pack)
          room.pack.hang (peg);
        else
          room.pack.take ();
      }
    } else if (intent == sleep_left || intent == sleep_right) {
      const int i = intent == sleep_right;
      const auto bed = displacement (i ? bastu_loft_model::right_bed
                                       : bastu_loft_model::left_bed);
      const auto front = displacement (x_of (bed), at::loft_level, 1030 * mm);
      if (mark == 0) {
        if (x_of (p) > 550 * mm &&
            !head (displacement (916 * mm, at::loft_level, 985 * mm)))
          return true;
        ++mark;
      }
      if (!head (front) ||
          !head (front + displacement (0 * mm, 0 * mm, 1.f * u::m), true))
        return true;
      const auto seat = terrain::nearest_image (
        site.world (bed), walker.position (), places_period ());
      if (!chair_taken (seat, places_period (), m_company.snapshots ())) {
        rest_shelter (session (),
                      { .seat = seat,
                        .forward = site.forward,
                        .return_spot = walker.position (),
                        .transfer = PlaceRest::Transfer::futon });
        room.bed = i;
        room.seated = true;
      }
    } else if (visit_chair) {
      // Stay over the jetty until we can turn across the deck.
      if (mark == 0 && z_of (p) > 3390 * mm && x_of (p) > at::porch_break &&
          !head (displacement (at::landing_x, 0 * mm, 3110 * mm)))
        return true;
      // Skirt the chopping block, then the table. The widest part of
      // the deck runs beyond the jetty and leaves a passage by the mugs.
      const auto& chair = sauna_chairs ()[intent == right_seat ? 1 : 0];
      if (mark == 0) {
        if (x_of (p) > -1340 * mm &&
            !head (displacement (-1270 * mm, 0 * mm, 3600 * mm)))
          return true;
        mark = 1;
      }
      const auto front = displacement (x_of (chair.cushion), 0 * mm, 3760 * mm);
      if (mark == 1) {
        if (!head (front))
          return true;
        ++mark;
      }
      if (!head (front + along (chair.facing, 1.f * u::m), true))
        return true;
      const auto seat = site.world (
        chair.cushion - along (unit_direction (Vec3 (0, 1, 0)), 431 * mm));
      const auto return_to = walker.position ();
      const auto period = places_period ();
      const auto local_seat = terrain::nearest_image (seat, return_to, period);
      if (chair_taken (local_seat, period, m_company.snapshots ())) {
        room.intent = none;
        return false;
      }
      sit_bench (
        session (),
        { .seat = local_seat,
          .forward =
            direction_of (oriented (site, along (chair.facing, 1.f * u::m))),
          .return_spot = return_to,
          .transfer = intent == right_seat ? PlaceRest::Transfer::right_chair
                                           : PlaceRest::Transfer::left_chair });
      room.seated = room.on_porch = true;
    } else if (intent == split) {
      if (!head (displacement (180 * mm, 0 * mm, 2900 * mm)) ||
          !head (at::block, true))
        return true;
    } else if (intent == enter || intent == leave || intent == open ||
               intent == close || intent == bathe || intent == cool ||
               intent == open_inner || intent == close_inner) {
      const bool inner = intent == bathe || intent == cool ||
                         intent == open_inner || intent == close_inner;
      const auto step =
        inner ? SaunaAction::toggle_door : SaunaAction::toggle_entry;
      const auto& ajar = inner ? room.heat.door_open : room.heat.entry_open;
      const auto travel = inner ? room.door : room.entry;
      const bool cross =
        intent == enter || intent == leave || intent == bathe || intent == cool;
      const bool inward =
        intent == enter || intent == bathe ||
        (!cross && (inner ? x_of (p) > at::partition : !within (p)));
      const auto lake = inner ? displacement (3400 * mm, 0 * mm, 991 * mm)
                              : displacement (at::entry_x, 0 * mm, 2780 * mm);
      const auto land = inner ? displacement (1445 * mm, 0 * mm, 983 * mm)
                              : displacement (at::entry_x, 0 * mm, 927 * mm);
      // The bag belongs to the visitor through the entire visit. Only
      // leaving by the outside door takes it off the hook.
      if (intent == leave && room.pack.hanging () && mark == 0) {
        const auto peg = room.pack.peg;
        if (!head (SaunaPack::stance (peg)) ||
            !head (displacement (4280 * mm, 0 * mm, z_of (p)), true))
          return true;
        room.pack.take ();
        ++mark;
        return true;
      }
      if (mark < 2) {
        if (!head (inward ? lake : land))
          return true;
        mark = 2;
      }
      if (mark == 2) {
        if (!head (inner ? at::inner_sill : at::threshold, true))
          return true;
        ++mark;
      }
      if (cross && mark == 3) {
        if (!ajar)
          tend_sauna (step);
        if (travel < .85f * proportion[one] || !head (inward ? land : lake))
          return true;
        if (ajar)
          tend_sauna (step);
        ++mark;
      }
      if (intent == enter && !room.pack.assigned ()) {
        const auto peg = m_company.sauna_cast.free_peg ();
        if (peg >= 0) {
          if (!head (SaunaPack::stance (peg)) ||
              !head (displacement (4280 * mm, 0 * mm, z_of (p)), true))
            return true;
          room.pack.hang (peg);
        }
      }
    } else if (within (p)) {
      if (intent == sit) {
        const auto x = seat_x (site, places_period (), m_company);
        if (!x) {
          room.intent = none;
          return false;
        }
        if (!head (displacement (*x, 0 * mm, 105 * mm)) ||
            !head (displacement (*x, 0 * mm, 1530 * mm), true))
          return true;
        sauna_seat (true);
      } else {
        if (!head (hearth ? at::hearth_stance : at::stance) ||
            !head (hearth ? at::hearth_aim : at::aim, true))
          return true;
      }
    } else {
      room.intent = none;
      return false;
    }
    if (intent == pour)
      room.lift ();
    else if (const auto action = sauna_action (intent, room.heat)) {
      if (hearth)
        room.stove.start (room.heat, *action);
      else
        tend_sauna (*action);
    }
    room.intent = none;
    return true;
  }

  bool MoppeGame::sauna_key (platform::Key key, bool pad) {
    if (!m_places.sauna || logic ().m_doing != Doing::on_foot () ||
        logic ().m_on_moon || m_interaction.trees ())
      return false;
    using namespace sauna_trip;
    using platform::Key;
    using enum SaunaIntent;
    auto& room = logic ().m_sauna;
    if (room.film)
      return false;
    if (logic ().m_camp.resting)
      return room.seated && key == Key::E && sauna_seat (false);
    const auto& hut = *m_places.sauna;
    const auto p =
      hut.local (session ().walker ().position (), places_period ());
    if (y_of (p) > 3.3f * u::m || y_of (p) < -.5f * u::m)
      return false;
    const auto use = room.use (p, hut.landing, pad);
    if (key == Key::E) {
      if (!use.label)
        return false;
      if (use.intent != none)
        return choose_sauna (use.intent);
      const auto fixture = use.fixture;
      const auto offer = sauna_offer (fixture, room.heat, room.area, false);
      if (!offer.count)
        return false;
      m_live_input.clear ();
      m_point.cancel_route ();
      const auto focus = fixture == SaunaOffer::landing ? sauna_ladder::top
                         : fixture == SaunaOffer::sill  ? at::threshold
                         : fixture == SaunaOffer::stove ? at::stones
                                                        : at::inner_sill;
      m_point.subject = hut.world (focus);
      m_point.target = PointTarget { m_point.subject, offer };
      m_interaction.show (offer);
      m_heads_up.wheel.offer (m_interaction.current (), pad);
      sync_pointer_capture ();
      return true;
    }
    if (key == Key::R && use.intent == split)
      return choose_sauna (split);
    if (room.area != SaunaArea::hot)
      return false;
    if (key == Key::T)
      return choose_sauna (room.heat.can (SaunaAction::light) ? light : feed);
    if (key == Key::R)
      return choose_sauna (room.heat.draft_open ? bank : draw);
    return false;
  }

  void MoppeGame::step_sauna (InputFrame& input, seconds_t dt) {
    if (!m_places.sauna)
      return;
    using namespace sauna_trip;
    const auto& hut = *m_places.sauna;
    auto& room = logic ().m_sauna;
    auto& walker = session ().walker ();
    const bool foot = logic ().m_doing == Doing::on_foot ();
    if (!foot)
      room.ladder = SaunaRoom::Traverse::off;
    if (room.climbing ()) {
      room.travelled += dt;
      const auto on_ladder = sauna_ladder::at (room.progress ());
      const auto target = terrain::nearest_image (
        hut.world (on_ladder), walker.position (), places_period ());
      const auto facing = direction_of (
        oriented (hut, displacement (-1.f * u::m, 0 * mm, 0 * mm)));
      walker.spawn (target, facing);
      if (room.travelled >= sauna_ladder::duration)
        room.ladder = SaunaRoom::Traverse::off;
      input = {};
    }
    const auto p = hut.local (walker.position (), places_period ());
    const bool upstairs =
      foot && y_of (p) > 2290 * mm && x_of (p) > -at::half_width &&
      x_of (p) < at::half_width && abs (z_of (p)) < at::half_depth;
    const auto in_room = foot && (within (p) || upstairs || room.climbing ());
    const auto by_door = foot && abs (x_of (p) - at::entry_x) < 510 * mm &&
                         abs (y_of (p)) < 500 * mm &&
                         abs (z_of (p) - at::half_depth) < 700 * mm;
    const auto at_inner = in_room && !upstairs &&
                          abs (z_of (p) - 1000 * mm) < 486 * mm &&
                          abs (x_of (p) - at::partition) < 485 * mm;
    if (by_door && !room.heat.entry_open &&
        abs (z_of (p) - at::half_depth) < 520 * mm)
      tend_sauna (SaunaAction::toggle_entry);
    if (at_inner && !room.heat.door_open)
      tend_sauna (SaunaAction::toggle_door);
    const auto on_deck = z_of (p) > -1940 * mm && z_of (p) < 3650 * mm &&
                         x_of (p) > -2480 * mm && x_of (p) < at::porch_right;
    const auto on_pier =
      abs (x_of (p) - at::landing_x) < 810 * mm && z_of (p) > at::half_depth &&
      z_of (p) < std::min (7650 * mm, at::deck_end + hut.landing);
    const bool veranda =
      x_of (p) >= at::porch_left && x_of (p) < at::porch_break &&
      z_of (p) > at::half_depth && z_of (p) <= at::porch_front;
    const bool near = in_room || (foot && (on_deck || on_pier || veranda) &&
                                  abs (y_of (p)) < 1750 * mm);
    // On the marked walk, take up the lake-side view before the
    // adventure camera's boom runs into the end wall or the eaves.
    const bool arriving =
      foot && m_point.look_ahead && !m_point.path.empty () &&
      z_of (p) > 0 * mm && abs (y_of (p)) < 1800 * mm &&
      hypot (x_of (p) - at::entry_x, z_of (p) - at::half_depth) < 8300 * mm;
    if (room.under_roof && !in_room)
      room.pack = {};
    room.under_roof = in_room;
    room.area = !in_room                   ? SaunaArea::outside
                : upstairs                 ? SaunaArea::loft
                : x_of (p) > at::partition ? SaunaArea::lobby
                                           : SaunaArea::hot;
    if (!logic ().m_camp.resting)
      room.seated = room.on_porch = false;
    room.bedding = {};
    if (room.bed >= 0) {
      auto& load = room.bedding[room.bed];
      load = place_rest_load (logic ().m_camp, logic ().m_total_time);
      if (!room.seated && load == proportion_t {})
        room.bed = -1;
    }
    for (const auto& peer : m_company.snapshots ()) {
      if (peer.place_rest.transfer != PlaceRest::Transfer::futon)
        continue;
      const auto bed = hut.local (peer.place_rest.seat, places_period ());
      auto& cover = room.bedding[x_of (bed) > -.8f * u::m];
      cover = std::max (cover, peer.place_rest_load);
    }
    if (room.seated && !m_company.snapshots ().empty ()) {
      auto& place = logic ().m_camp.place_rest;
      const auto period = places_period ();
      if (room.on_porch || room.bed >= 0) {
        if (m_company.link && chair_taken (place.seat,
                                           period,
                                           m_company.snapshots (),
                                           m_company.link->player ()))
          sauna_seat (false);
      } else if (const auto x = seat_x (hut, period, m_company, place.seat))
        place.seat = seat_at (hut, *x, place.seat, period);
      else
        sauna_seat (false);
    }
    const auto jammed = .56f * proportion[one];
    const bool stop = room.door < jammed;
    const bool front = room.entry < jammed;
    auto pace = logic ().m_day_haste;
    if (!m_company.peers.empty ()) {
      // Only a bather waiting here may hurry a shared fire. A camper
      // sleeping across the lake must not spend that bather's fuel.
      pace = room.seated ? std::min (pace, 24.f * scale_factor[one])
                         : 1.f * scale_factor[one];
      for (const auto& peer : m_company.peers)
        pace = std::max (
          pace,
          sauna_pace (peer.track, m_company.pose_heard, hut, places_period ()));
    }
    const auto stove_time = dt * pace.numerical_value_in (one);
    const auto snow = world_ground ().snow_cover (plan (hut.at));
    if (room.advance (
          dt,
          stove_time,
          sauna_celsius (5.f - 16.f * snow.numerical_value_in (one)),
          in_room || (by_door && room.entry > .5f * proportion[one]),
          near || arriving || room.film))
      tend_sauna (SaunaAction::pour);
    if (const auto action = room.stove.step (dt))
      tend_sauna (*action);
    if (stop != (room.door < jammed) || front != (room.entry < jammed))
      m_places.sauna_doors (
        m_trunk_field, room.entry < jammed, room.door < jammed);
    if (!foot) {
      room.intent = SaunaIntent::none;
      return;
    }
    if (room.film) {
      input = {};
      const auto before = room.beat;
      const auto act = room.direct ();
      if (act != SaunaIntent::none)
        choose_sauna (act);
      if (room.quicken)
        input.drive = .83f * control_signal[one];
      // In a two-player take the first arrival notices the second
      // settling in. Send ordinary gaze input so both cameras see it.
      if (room.on_porch && room.seated) {
        const auto& seat = logic ().m_camp;
        const bool left =
          seat.place_rest.transfer == PlaceRest::Transfer::left_chair;
        const auto& other = sauna_chairs ()[left ? 1 : 0];
        const bool together = chair_taken (
          hut.world (other.cushion), places_period (), m_company.snapshots ());
        const auto age = seconds_value (
          seconds_between (logic ().m_total_time, seat.rest_time));
        const auto q = age - (left ? 2.45f : 2.35f);
        const auto turn =
          together
            ? smoothstep (0, 1.16f, q) -
                smoothstep (left ? 3.28f : 4.65f, left ? 4.53f : 5.57f, q)
            : 0.f;
        const auto nod =
          smoothstep (1.36f, 1.86f, q) - smoothstep (1.86f, 2.5f, q);
        const auto toward = left ? -1.f : 1.f;
        const auto desired = toward * (1.24f * turn - .13f) * u::rad;
        const auto pitch =
          (.046f - turn * (.08f + .212f * nod)) * inclination[u::rad];
        const auto ease =
          smoothstep (0.f, 1.f, age) * std::min (1.f, 8.f * seconds_value (dt));
        input.look_yaw = (desired - seat.gaze_yaw) * ease;
        input.look_pitch =
          (pitch - seat.gaze_pitch).numerical_value_in (u::rad) * ease * u::rad;
      }
      const auto t = seconds_value (room.visit);
      if (before != room.beat || int (t * 60) % 120 == 1 ||
          room.splash == seconds_t {})
        std::cerr << "moppe: sauna " << t << "s mark " << int (room.beat)
                  << " at " << meters_value (x_of (p)) << " "
                  << meters_value (y_of (p)) << " " << meters_value (z_of (p))
                  << " bench " << sauna_degrees (room.heat.bench) << " stones "
                  << sauna_degrees (room.heat.stones) << " steam "
                  << room.heat.steam.numerical_value_in (one) << " door "
                  << room.heat.door_open << " sit " << room.seated << " ladles "
                  << room.heat.ladles () << '\n';
      if (room.beat == SaunaRoom::Beat::outside) {
        const auto look = displacement (635 * mm, 0 * mm, 6900 * mm);
        walk (walker, input, oriented (hut, look - p), dt, true);
        return;
      }
    }
    const auto& camp = logic ().m_camp;
    const bool stepping_down =
      !camp.resting && camp.place_rest.animated () &&
      place_rest_load (camp, logic ().m_total_time) > proportion_t {};
    room.destination.reset ();
    if (room.busy () || stepping_down)
      input = {};
    else
      sauna_walk (input, dt, p);
  }

  static void place_sauna_lens (FrameViewInput& input,
                                const SaunaSite& hut,
                                position_t base,
                                SaunaLens shot,
                                proportion_t blend) {
    using namespace sauna_trip;
    auto& camera = input.selected_camera;
    const auto v = blend.numerical_value_in (one);
    const auto view = shot.eye;
    const auto look = shot.focus;
    const auto shift = oriented (hut, view);
    const auto target = direction_of (oriented (hut, look - view));
    auto const prior = camera.position;
    auto travel = shift - quantity_cast<isq::displacement> (prior - base);
    if (v == 1.f) {
      camera.position = base + quantity_cast<isq::position_vector> (shift);
      camera.eye_residual = eye_residual (base, shift, camera.position);
    } else {
      travel *= v;
      camera.position = prior + quantity_cast<isq::position_vector> (travel);
      camera.eye_residual = eye_residual (prior, travel, camera.position);
    }
    camera.forward =
      unit_direction (normalized (direction_value (camera.forward) * (1.f - v) +
                                  direction_value (target) * v));
    const auto lens = shot.lens;
    const auto start = gameplay_field_of_view (input);
    camera.field_of_view = start + (lens - start) * v;
    camera.view = Mat4::look_at (
                    Vec3 (), direction_value (camera.forward), Vec3 (0, 1, 0)) *
                  Mat4::translation (-position_value (camera.position));
    input.capture_field_of_view = camera.field_of_view;
    input.reveal_player = true;
    input.hide_player = false;
  }

  size_t MoppeGame::sauna_insert (FrameViewInput& input) const {
    static const SaunaInserts cuts (environment ("MOPPE_SAUNA_INSERTS"));
    const auto time = logic ().m_sauna.visit;
    const auto id = cuts.camera (time);
    if (!id || !m_places.sauna)
      return 0;
    const auto& hut = *m_places.sauna;
    const auto base =
      terrain::nearest_image (hut.at, subject_position (), places_period ());
    const auto lens = cuts.shots[id - 1].at (time);
    place_sauna_lens (input, hut, base, lens, 1.f * proportion[one]);
    input.override_depth_of_field =
      FrameDepthOfField { .focus_distance =
                            (lens.focus - lens.eye).magnitude (),
                          .max_blur = 3.8f * u::pt,
                          .near_strength = .77f * proportion[one],
                          .far_strength = .45f * proportion[one] };
    return id;
  }

  void MoppeGame::frame_sauna (FrameViewInput& input) const {
    using namespace sauna_trip;
    const auto& room = logic ().m_sauna;
    if (!m_places.sauna || room.view <= proportion_t {})
      return;
    const auto& hut = *m_places.sauna;
    const auto base =
      terrain::nearest_image (hut.at, subject_position (), places_period ());
    const auto pr = std::clamp (room.inside.numerical_value_in (one), 0.f, 1.f);
    const auto v = smoothstep (0, 1, room.view.numerical_value_in (one));
    const auto a = smoothstep (0, 1, pr);
    const auto t = seconds_value (room.visit);
    const auto local =
      hut.local (session ().walker ().position (), places_period ());
    const auto move =
      room.film ? smoothstep (.42f, 4.4f, t)
                : 1.f - smoothstep (2.65f, 7.2f, meters_value (z_of (local)));
    const auto push = smoothstep (0, 1, room.closer.numerical_value_in (one));
    const auto rest = smoothstep (0, 1, room.linger.numerical_value_in (one));
    // Move the eye up and back as the roof clears. Keep the height of
    // the field at the subject continuous, including in the middle of
    // the move. Interpolating two lens angles here swells the doorway.
    const auto close = room.film ? push : .59f * push;
    auto shot = sauna_lens (
      { .inside = a * proportion[one],
        .approach = move * proportion[one],
        .push = close * proportion[one],
        .rest = rest * proportion[one],
        .porch = smoothstep (0, 1, room.veranda.numerical_value_in (one)) *
                 proportion[one],
        .foyer = smoothstep (0, 1, room.foyer.numerical_value_in (one)) *
                 proportion[one],
        .upstairs = room.upstairs,
        .profile = room.profile,
        .aspect = input.aspect });
    if (!room.film && !room.under_roof && x_of (local) > at::entry_x) {
      // Follow the last few strides along the gable. Settle into the
      // regular porch composition as the walker reaches the door.
      const auto dx = std::clamp (
        x_of (local) - at::entry_x - 300 * mm, meters_t {}, 8.f * u::m);
      const auto dz = std::clamp (z_of (local) - 2.67f * u::m, meters_t {}, dx);
      shot.eye += displacement (dx, .45f * dx, dz);
      shot.focus += displacement (dx, {}, .5f * dz);
    }
    if (room.film) {
      static const auto dolly =
        SaunaDolly::parse (environment ("MOPPE_SAUNA_DOLLY"));
      if (dolly)
        shot = dolly->at (room.visit);
    }
    place_sauna_lens (input, hut, base, shot, v * proportion[one]);
  }

  void MoppeGame::draw_sauna_effects_layer (render::Renderer& r,
                                            const FrameView& frame) {
    if (!m_places.sauna)
      return;
    auto hut = *m_places.sauna;
    hut.at =
      terrain::nearest_image (hut.at, frame.camera.position, places_period ());
    if ((hut.at - frame.camera.position).magnitude () > 110.f * u::m)
      return;
    const auto& room = logic ().m_sauna;
    m_world_dl.clear (frame.camera.position);
    draw_sauna_water (
      m_world_dl, hut, m_company.sauna_cast.scene (room), frame);
    draw_sauna_effects (m_world_dl, hut, room, frame, room.revealed (), r);
    if (!m_world_dl.empty ())
      r.draw_list (m_world_dl);
  }
}
