#include <moppe/game/game.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iostream>

namespace moppe::game {
  namespace cable {
    const auto up = unit_direction (Vec3 (0, 1, 0));
    constexpr auto clearance = 5.f * u::m;
    constexpr auto hanger = 3.4f * u::m;
    constexpr auto reach = 10.f * u::m;
    constexpr auto relief = 15.f * u::s;
    constexpr auto departure = 4.f * u::s;
    constexpr auto slack = .048f;
    constexpr auto payload = .018f;

    // Impulse response of the hanger or the much stiffer rope. Sample
    // from the shared travel clock so joining mid-swing needs no warmup.
    auto rebound (seconds_t age, radians_per_second_t rate) {
      if (age < seconds_t {})
        return 0.f;
      return std::exp (-.32f * seconds_value (age)) * libm::sin (age * rate);
    }

    seconds_t pull_age (const CableSignal& line) {
      const auto turns =
        int ((line.travel / line.pull).numerical_value_in (one));
      return line.travel - turns * line.pull;
    }

    radians_t swing_limit (const CableSignal& line) {
      return line.repaired ()
               ? radians_t {}
               : CableCar::free_swing - .062f * u::rad * line.catches;
    }

    radians_t lean (seconds_t swing, radians_t amplitude) {
      const auto phase = swing * (2.4f * u::rad / u::s);
      return amplitude *
             libm::sin (phase + .24f * libm::sin (.46f * phase) * u::rad);
    }

    struct Suspension {
      meters_t rope {}, body {};
    };

    // Solve once on the common crossing clock. A late passenger can sample
    // the same gust halfway through without sending velocities on the wire.
    Suspension suspension (seconds_t time) {
      static constexpr int hz = 60;
      constexpr int end =
        hz * int (CableSignal::duration.numerical_value_in (u::s));
      static const auto ride = [] {
        std::array<Suspension, end + 1> track {};
        constexpr auto dt = 1.f * u::s / hz;
        constexpr auto gravity = 9.81f * u::m / u::s / u::s;
        speed_t rope {}, body = .78f * u::m / u::s;
        // Gaps between the trees, open water and the lee of the tower.
        // Signed peaks are lateral accelerations, with a soft attack and tail.
        struct Gust {
          seconds_t start, width;
          metres_per_second_squared_t peak;
        };
        constexpr auto gust = [] (auto start, auto width, auto peak) {
          return Gust { start * u::s, width * u::s, peak * u::m / u::s / u::s };
        };
        constexpr Gust wind[] = {
          gust (4.f, 2.8f, .58f),     gust (13.f, 1.7f, -.88f),
          gust (17.f, 4.2f, -.47f),   gust (26.f, 2.f, 1.1f),
          gust (32.f, 3.7f, -.62f),   gust (41.f, 2.5f, .69f),
          gust (46.9f, 3.3f, -1.08f), gust (49.6f, 1.3f, .52f),
          gust (58.f, 2.1f, .95f),    gust (66.f, 4.6f, .58f),
          gust (73.f, 2.4f, -.76f),   gust (76.f, 3.1f, 1.24f),
          gust (83.f, 1.5f, -.51f),   gust (86.4f, 2.5f, 1.04f),
          gust (94.f, 3.5f, -.75f),   gust (104.f, 2.f, .81f),
          gust (109.f, 1.3f, -.65f),  gust (117.f, 3.8f, -.97f),
          gust (126.f, 1.9f, .84f),   gust (132.f, 4.5f, -.5f),
          gust (143.f, 3.f, .85f),    gust (147.f, 1.75f, .64f),
          gust (156.f, 2.6f, -.83f),  gust (167.f, 3.f, .75f),
          gust (175.f, 1.3f, -.42f),
        };
        for (int i = 1; i <= end; ++i) {
          const auto t = i * dt;
          metres_per_second_squared_t push {};
          for (const auto& g : wind) {
            if (g.start > t)
              break;
            if (t < g.start + g.width) {
              const auto x =
                seconds_value (t - g.start) / seconds_value (g.width);
              push += g.peak * (16.f * x * x * (1.f - x) * (1.f - x));
            }
          }
          // The shoe kicks twice, as the front and rear axles come off
          // the guide. The returning rope tugs back on the hanging mass.
          if (i == end / 2)
            body -= 1.12f * u::m / u::s;
          if (i == end / 2 + 9)
            rope += .64f * u::m / u::s;
          const auto [x, y] = track[i - 1];
          const auto pull =
            gravity * ((y - x) / hanger) + .38f * (body - rope) / u::s;
          body += (push - pull) * dt;
          rope += (1.6f * pull + .28f * push - 17.f * x / u::s / u::s -
                   1.55f * rope / u::s) *
                  dt;
          track[i] = { x + rope * dt, y + body * dt };
        }
        return track;
      }();
      const auto step =
        std::clamp (seconds_value (time) * hz, 0.f, float (end));
      const auto i = std::min (int (step), end - 1);
      const auto& a = ride[i];
      const auto& b = ride[i + 1];
      const auto dock = std::min (1.f, (end - step) / (3.f * hz));
      return { (a.rope + (b.rope - a.rope) * (step - i)) * dock,
               (a.body + (b.body - a.body) * (step - i)) * dock };
    }
  }

  const char* CableCar::label () const {
    constexpr const char* names[] = { nullptr,    "Meet Oskars", "Wind",
                                      "Start",    "Tighten",     "Tow up",
                                      "Climb in", "Brake",       "Board",
                                      "Step out", "Supper",      "Stand up" };
    return names[action];
  }

  const char* CableCar::cue () const {
    if (line.arrived ())
      return !line.boarded           ? nullptr
             : supper > seconds_t {} ? "Home with Oskars"
                                     : "Arrived  /  Supper";
    if (*countdown)
      return countdown;
    if (line.boarded)
      return line.crossing == seconds_t {} ? "Waiting for friends" : nullptr;
    if (line.repaired ())
      return "3 / 3   All aboard!";
    if (action == prime)
      return "Generator  /  Start motor";
    if (!(line.latched & CableSignal::met))
      return action == climb  ? "Tow to hut"
             : action == meet ? "Last cable car"
             : team && (line.latched & CableSignal::power)
               ? "Waiting for Oskars"
               : "Red flags to hut";
    if (line.cradle) {
      if (action == steady)
        return in_green () ? "Rider  /  Brake now!"
                           : "Rider  /  Wait for green";
      if (line.pulls <= line.catches)
        return "Rider  /  Waiting for drum";
      if (line.trims <= line.catches)
        return "Rider  /  Waiting for generator";
      constexpr const char* stops[] = { "Rider  /  Stop 1 of 3",
                                        "Rider  /  Stop 2 of 3",
                                        "Rider  /  Stop 3 of 3" };
      return stops[line.catches];
    }
    if (action == wind)
      return !team                               ? "Solo  /  Wind then ski red"
             : line.catches                      ? "Hut  /  Wind again"
             : line.latched & CableSignal::power ? "Hut  /  Wind the drum"
                                                 : "One winds  /  One skis red";
    if (action == tighten)
      return in_green () ? "Generator  /  Tighten now!"
                         : "Generator  /  Wait for green";
    if (action == climb)
      return !line.running () ? "Tow to hut"
             : rider          ? "Generator  /  Stay here"
                              : "Rider  /  Tow to cradle";
    if (action == clip)
      return "Rider  /  Cradle";
    if (!(line.latched & CableSignal::drive))
      return team ? "One winds  /  One skis red" : "Solo  /  Wind at hut";
    if (team && wound)
      return rider ? "Hut  /  Wait for brake" : "Hut  /  Stay by drum";
    if (rider)
      return "Generator  /  Wait for brake";
    if (!line.running ())
      return team ? "Rider  /  Red to generator" : "Solo  /  Red to generator";
    return "Rider  /  Yellow to cradle";
  }

  // Only travel drives the drum. Latching the brake (even in a late
  // snapshot) must not move a stopped carriage or restart its rebound.
  seconds_t CableSignal::haul () const {
    const auto age = cable::pull_age (*this);
    return travel - age + portion (pull, band (seconds_t {}, pull, age));
  }

  proportion_t CableCar::carriage (bool service) const {
    if (!service)
      return band (seconds_t {}, line.duration, line.crossing);
    return (.476f + .036f * seconds_value (line.haul ()) /
                      seconds_value (line.approach)) *
           proportion[one];
  }

  position_t CableCar::cable (proportion_t at, bool service) const {
    const auto t = at.numerical_value_in (one);
    const auto tent = 1.f - std::abs (2.f * t - 1.f);
    // Superpose the weight of the rope (parabola) and a travelling
    // point load (two straight segments), pinned at all three supports.
    const auto load = carriage (service).numerical_value_in (one);
    const auto x = 2.f * t - (load < .5f ? 0.f : 1.f);
    const auto a = 2.f * load - (load < .5f ? 0.f : 1.f);
    const auto influence = std::max (0.f, std::min (x, a) - x * a);
    const auto tension = service && loose > proportion_t {}
                           ? 1.f + .11f * loose.numerical_value_in (one) *
                                     libm::sin (swing * (4.8f * u::rad / u::s))
                           : 1.f;
    const auto sag =
      span * (tent * (1.f - tent) * cable::slack * tension +
              influence * cable::payload * (service ? .5f : 1.f));
    const auto age =
      service ? cable::pull_age (line) : line.crossing - .5f * line.duration;
    auto bounce = cable::rebound (age, 5.7f * u::rad / u::s) * .46f * u::m *
                  std::min (1.f, influence * 56.f);
    if (service) {
      constexpr auto take_up = .15f * u::s;
      constexpr auto settle = 1.f * u::s;
      bounce = portion (bounce, band (seconds_t {}, take_up, age));
      bounce = portion (bounce, band (line.pull, line.pull - settle, age));
    }
    const auto sway =
      service ? meters_t {}
              : cable::suspension (line.crossing).rope * (4.f * influence);
    return top + (bottom - top) * t +
           as_move (
             along (right, sway) +
             along (cable::up, cable::clearance + rise * tent - sag + bounce));
  }

  radians_t CableCar::roll () const {
    const auto state = cable::suspension (line.crossing);
    return libm::atan2 (meters_value (state.body - state.rope),
                        meters_value (cable::hanger));
  }

  Mat4 CableCar::cabin_axes () const {
    constexpr auto rate = 2.05f * u::rad / u::s;
    const auto t = line.crossing;
    const auto pitch =
      (.066f * cable::rebound (t, rate) -
       .093f * cable::rebound (t - .5f * line.duration, rate)) *
      u::rad;
    return Mat4::basis (direction_value (right),
                        Vec3 (0, 1, 0),
                        direction_value (forward)) *
           Mat4::rotation (roll (), Vec3 (0, 0, 1)) *
           Mat4::rotation (pitch, Vec3 (1, 0, 0));
  }

  void CableCar::advance_swing (seconds_t dt) {
    swing += dt;
    // The needle and brake take effect immediately. The suspended load
    // and the rope take up the change over the next fraction of a swing.
    constexpr auto damping = 6.f / u::s;
    const auto response = smoothing_alpha (damping, dt);
    amplitude = lerp (amplitude, cable::swing_limit (line), response);
    const bool slack = line.trims <= line.catches && !line.repaired ();
    loose =
      lerp (loose, slack ? 1.f * proportion[one] : proportion_t {}, response);
  }

  radians_t CableCar::tilt () const {
    return cable::lean (swing, cable::swing_limit (line));
  }

  radians_t CableCar::cradle_tilt () const {
    return cable::lean (swing, amplitude);
  }

  position_t CableCar::trolley () const {
    const auto angle = cradle_tilt ();
    return cable (carriage (true), true) +
           as_move (
             along (right, 3.2f * u::m + cable::hanger * libm::sin (angle)) -
             along (cable::up, cable::hanger * libm::cos (angle)));
  }

  position_t CableCar::cabin () const {
    const auto hanger = cabin_axes ().transform_vector (
      Vec3 (0, meters_value (cable::hanger), 0));
    return cable (carriage (false)) - as_move (displacement (hanger));
  }

  void MoppeGame::clear_cable_sites () {
    const auto& c = logic ().m_cable;
    for (auto at : { c.top, c.bottom, c.generator }) {
      const auto radius = at == c.top ? 16.f : at == c.bottom ? 37.f : 3.f;
      for (const auto& tree : m_forest.gather_trunks (at, radius * u::m)) {
        const auto d =
          terrain::nearest_image (tree.root, at, places_period ()) - at;
        const auto x = dot (d, c.right), z = dot (d, c.forward);
        if (at == c.top) {
          const bool hut = x > -13.f * u::m && x < -5.f * u::m &&
                           z > -1.f * u::m && z < 7.f * u::m;
          if (!hut &&
              (abs (x) > 6.f * u::m || z < -7.f * u::m || z > 4.f * u::m))
            continue;
        } else if (at == c.bottom) {
          if (z < -5.f * u::m || z > 33.f * u::m ||
              abs (x) > (z < 10.f * u::m ? 6.f : 14.f) * u::m ||
              (z > 26.f * u::m && x > 0.f * u::m))
            continue;
        }
        m_forest.mark_felled (tree.tree_index);
        m_trunk_field.remove_tree (tree.tree_index);
        if (m_renderer)
          m_renderer->remove_forest_tree (tree.tree_index);
      }
    }
  }

  void MoppeGame::start_cable (std::string_view shot) {
    if (!m_heads_up.ski_run) {
      std::cerr << "moppe: no snowy cable route here\n";
      return;
    }
    if (logic ().m_on_moon)
      return_to_earth ();
    const auto& run = *m_heads_up.ski_run;
    session ().set_mode (Doing::on_foot ());
    m_point.cancel_route ();
    m_point.target.reset ();
    if (m_ready)
      teleport_from_map (plan (run.start));
    auto& car = logic ().m_cable;
    // A fresh visit joins the party still working on this day's line.
    // A completed crossing belongs to yesterday, never to the replay.
    auto outing = car.line.outing + unsigned (car.line.arrived ());
    for (const auto& peer : m_company.peers)
      if (peer.snapshot) {
        const auto& s = peer.snapshot->cable;
        outing = std::max (outing, s.outing + unsigned (s.arrived ()));
      }
    car = {};
    auto& line = car.line;
    line.outing = std::max (1u, outing);
    car.start = run.start;
    car.forward = run.downhill;
    car.right =
      unit_direction (cross (Vec3 (0, 1, 0), direction_value (car.forward)));
    const auto ground = world_ground ();
    const auto foot = [&] (meters_t d, meters_t side = {}) {
      return ground.on_ground (
        plan (run.start +
              as_move (along (car.forward, d) + along (car.right, side))));
    };
    auto hut = .25f * run.length;
    // Keep the entire approach to the keeper clear of trunks.
    for (int i = 0; i < 32; ++i) {
      const auto d = hut + (i % 2 ? -1 : 1) * ((i + 1) / 2) * 3.f * u::m;
      if (d >= 18.f * u::m && d < run.length * .45f &&
          ground.open (plan (foot (d - 2.f * u::m, -1.f * u::m)),
                       4.f * u::m,
                       3.f * u::m)) {
        hut = d;
        break;
      }
    }
    line.hut = hut;
    car.top = foot (hut);
    car.generator = foot (run.length);
    car.path = foot (.62f * run.length, 9.f * u::m);
    // Look for a far bank beyond the ski run. Price a high tower by
    // checking both spans against the actual relief, including sag.
    meters_t best = -100000.f * u::m;
    for (auto d = run.length; d <= run.length + 900.f * u::m;
         d += 24.f * u::m) {
      const auto end = foot (d);
      if (d > run.length &&
          (!ground.open (plan (end), 3.f * u::m, 1.8f * u::m) ||
           y_of (end) > y_of (car.top)))
        continue;
      const auto length = d - hut;
      auto lift = 12.f * u::m;
      meters_t hollow {};
      for (int i = 1; i < 128; ++i) {
        const auto t = i / 128.f;
        const auto tent = 1.f - std::abs (2.f * t - 1.f);
        const auto depth = y_of (car.top) * (1.f - t) + y_of (end) * t -
                           y_of (foot (hut + length * t));
        hollow += depth / 128.f;
        lift =
          std::max (lift,
                    (1.f - tent) * length * (cable::slack + cable::payload) -
                      depth / tent);
      }
      const auto score = hollow + length * .045f - lift * 1.3f;
      if (score <= best)
        continue;
      best = score;
      car.span = length;
      car.bottom = end;
      car.rise = lift;
      car.tower = foot (hut + length * .5f);
    }
    // The village platform continues into a timber terrace. Set it above
    // the uphill edge so the snow cannot swallow the table or its guests.
    auto deck = y_of (car.bottom);
    for (int row = 3; row <= 9; row += 2)
      for (int side : { -3, 0, 3 })
        deck = std::max (
          deck,
          y_of (foot (hut + car.span + row * 1.f * u::m, side * 1.f * u::m)));
    // The terrace stands on short legs above snow and young spruce, which
    // have no solid trunks to clear with the mature trees.
    car.bottom = at_height (plan (car.bottom), deck + .85f * u::m);
    line.start = car.start;
    line.generator = car.generator;
    line.bottom = car.bottom;
    line.rise = car.rise;
    clear_cable_sites ();
    auto& walker = session ().walker ();
    // An invitation assigns the two stations, but does none of the work.
    if (shot.empty () && m_outing == OutingId::cable &&
        (m_joined || m_company.invite.outing == OutingId::cable)) {
      walker.spawn (m_joined ? foot (run.length, -2.f * u::m)
                             : foot (hut - 4.f * u::m),
                    run.downhill);
    } else {
      walker.spawn (run.start, run.downhill);
      walker.put_on_skis (active_surface (),
                          ground.snow_cover (plan (run.start)));
    }
    if (shot == "hut") {
      line.latched = CableSignal::met;
      walker.spawn (foot (hut - 2.f * u::m), run.downhill);
      car.meeting = 5.f * u::s;
    }
    if (shot == "motor") {
      walker.spawn (car.generator - as_move (along (car.right, 1.f * u::m)),
                    car.forward);
      line.latched = CableSignal::met | CableSignal::drive | CableSignal::power;
      line.pulls = 1;
    }
    if (shot == "pylon" || shot == "ride" || shot == "supper" ||
        shot == "tower" || shot == "gondola" || shot == "haul") {
      line.latched = 15;
      line.pulls = line.trims = 3;
      car.loose = {};
      line.cradle = shot == "pylon" || shot == "haul";
      line.travel = shot == "haul" ? seconds_t {}
                    : line.cradle  ? line.pull
                                   : line.approach;
      if (!line.cradle) {
        line.catches = 3;
        car.amplitude = {};
        line.boarded = true;
        line.crossing = shot == "ride"      ? 76.f * u::s
                        : shot == "tower"   ? 87.f * u::s
                        : shot == "gondola" ? 48.f * u::s
                                            : line.duration;
        if (shot == "supper")
          car.supper = 1.f * u::s;
      }
    }
    session ().orbit = run.downhill;
    session ().settle_camera (surface ());
    m_teleport_cut = true;
    std::cerr << "moppe: cable span " << meters_value (car.span) << " m, lift "
              << meters_value (car.rise) << " m, piste "
              << meters_value (run.length) << " m, skis " << walker.skiing ()
              << '\n';
  }

  bool MoppeGame::step_cable (InputFrame& input, seconds_t dt) {
    using C = CableCar;
    using S = CableSignal;
    auto& car = logic ().m_cable;
    auto& s = car.line;
    if (!s.outing)
      return false;
    auto& walker = session ().walker ();
    // The docked cabin hangs below head height. Put the traveller on
    // the approach, clear of both the cabin and the station uprights.
    const auto platform = [&] (position_t dock, direction_t away) {
      const auto gap = 2.f * u::m + mov::Character::radius *
                                      walker.scale ().numerical_value_in (one);
      return world_ground ().on_ground (
        plan (dock + as_move (along (away, gap))));
    };
    const auto near = [&] (position_t p) {
      return length (plan (p) - plan (walker.position ())) < cable::reach;
    };
    if (logic ().m_doing != Doing::on_foot () ||
        length (plan (walker.position ()) - plan (car.start)) >
          car.span + 300.f * u::m) {
      car = {};
      return false;
    }
    // Leave the village and the warm table in place while we walk home.
    if (s.arrived () && !s.boarded) {
      car.supper += dt;
      return false;
    }
    bool ready = true, occupied = false;
    const auto id = m_company.link ? m_company.link->player () : 0;
    // A later replay wins if two friends chose the outing before their
    // first snapshots arrived. Never take someone away from supper.
    for (const auto& peer : m_company.peers)
      if (peer.snapshot && !car.mounted () && !s.repaired () &&
          peer.snapshot->cable.outing > s.outing &&
          !peer.snapshot->cable.arrived ())
        s.outing = peer.snapshot->cable.outing;
    auto keeper = id;
    const S* route = &s;
    bool at_drum = false, at_motor = false;
    car.seat = 0;
    car.team = false;
    for (const auto& peer : m_company.peers) {
      if (!peer.snapshot || peer.snapshot->cable.outing != s.outing)
        continue;
      car.team = true;
      const auto& other = peer.snapshot->cable;
      if (peer.player < keeper) {
        keeper = peer.player;
        route = &other;
      }
      s.hear (other);
      ready &= other.boarded;
      occupied |= other.cradle && (!s.cradle || peer.player < id);
      if (const auto& operator_pose = peer.snapshot->walker;
          operator_pose && !other.cradle && !other.boarded) {
        const auto p = plan (operator_pose->position);
        at_drum |= length (p - plan (car.top)) < cable::reach;
        at_motor |= length (p - plan (car.generator)) < cable::reach;
      }
      if (peer.player < id)
        ++car.seat;
    }
    // A snowmobile can have moved since the season changed. Share the
    // keeper's run rather than leaving two groups on different slopes.
    if (route != &s && (route->start != s.start || route->bottom != s.bottom ||
                        route->generator != s.generator ||
                        route->rise != s.rise || route->hut != s.hut)) {
      const auto piste = plan (route->generator) - plan (route->start);
      const auto distance = length (piste);
      const auto end = length (plan (route->bottom) - plan (route->start));
      if (distance >= 89.f * u::m && distance <= 415.f * u::m &&
          end >= distance && end <= distance + 901.f * u::m &&
          route->hut >= 18.f * u::m && route->hut < distance * .46f) {
        const auto ground = world_ground ();
        const bool move =
          length (plan (route->start) - plan (s.start)) > cable::reach;
        car.start = s.start = route->start;
        car.generator = s.generator = route->generator;
        car.bottom = s.bottom = route->bottom;
        car.rise = s.rise = route->rise;
        car.forward = unit_direction (normalized (lift (plan_value (piste))));
        car.right = unit_direction (
          cross (Vec3 (0, 1, 0), direction_value (car.forward)));
        s.hut = route->hut;
        car.span = end - s.hut;
        car.top = ground.on_ground (plan (car.start) +
                                    plan (along (car.forward, s.hut)));
        car.path = ground.on_ground (plan (car.start) + piste * .62f +
                                     plan (along (car.right, 9.f * u::m)));
        car.tower = ground.on_ground (plan (car.cable (.5f * proportion[one])));
        clear_cable_sites ();
        if (move && !car.mounted ()) {
          walker.spawn (car.start, car.forward);
          walker.put_on_skis (active_surface (),
                              ground.snow_cover (plan (car.start)));
          session ().settle_camera (surface ());
          m_teleport_cut = true;
        }
      }
    }
    car.meeting = std::max (seconds_t {}, car.meeting - dt);
    car.advance_swing (dt);
    car.rider = occupied;
    const auto stop = (s.catches + 1) * S::pull;
    if (s.running () && !s.repaired () && (s.cradle || occupied)) {
      // The upper drum and lower brake release one section at a time.
      // Oskars takes over an unattended ratchet after a short wait.
      if (s.pulls <= s.catches || s.trims <= s.catches) {
        car.idle += dt;
        if (car.idle >= cable::relief && s.cradle) {
          if (!at_drum)
            s.pulls = s.catches + 1;
          if (!at_motor)
            s.trims = s.catches + 1;
        }
      } else {
        car.idle = {};
        s.travel = std::min (stop, s.travel + dt);
      }
    }
    if (s.cradle && (s.repaired () || occupied)) {
      s.cradle = false;
      walker.spawn (car.path, car.forward);
      session ().settle_camera (surface ());
      m_teleport_cut = true;
    }
    if (s.boarded && ready)
      car.waiting += dt;
    else
      car.waiting = {};
    if (s.boarded &&
        (car.waiting >= cable::departure || s.crossing > seconds_t {}))
      s.crossing = std::min (s.duration, s.crossing + dt);
    const auto action = [&] {
      if (s.arrived ())
        return car.supper > seconds_t {} ? C::leave : C::serve;
      if (s.boarded)
        return s.crossing == seconds_t {} ? C::step_out : C::none;
      if (s.repaired ())
        return C::board;
      if (s.cradle)
        return s.travel >= stop ? C::steady : C::none;
      if (near (car.top) && !(s.latched & S::met))
        return C::meet;
      if (car.team && near (car.generator) && !(s.latched & S::met))
        return s.latched & S::power ? C::none : C::prime;
      if (!(s.latched & S::met))
        return near (car.generator) ? C::climb : C::none;
      if (near (car.top) && s.pulls <= s.catches)
        return C::wind;
      if (near (car.generator)) {
        if (!(s.latched & S::power))
          return C::prime;
        if (s.trims <= s.catches)
          return C::tighten;
        return C::climb;
      }
      if (near (car.path) && !occupied && s.running ())
        return C::clip;
      return C::none;
    }();
    car.action = action;
    if ((input.use || car.pressed) && action != C::none) {
      input.use = input.use_held = false;
      car.action = C::none;
      switch (action) {
      case C::meet:
        s.latched |= S::met;
        car.meeting = 5.f * u::s;
        walker.spawn (platform (car.top, -car.forward), car.forward);
        m_point.cancel_route ();
        m_teleport_cut = true;
        m_phone.remember ("Oskars and the last cable car");
        break;
      case C::wind:
        s.latched |= S::drive;
        s.pulls = s.catches + 1;
        car.wound = true;
        if (car.meeting > seconds_t {}) {
          car.meeting = {};
          m_teleport_cut = true;
        }
        walker.put_on_skis (
          active_surface (),
          world_ground ().snow_cover (plan (walker.position ())));
        break;
      case C::prime:
        s.latched |= S::power;
        walker.spawn (car.generator - as_move (along (car.right, 1.f * u::m)),
                      car.forward);
        car.swing = {};
        break;
      case C::tighten:
        if (car.in_green ()) {
          s.latched |= S::tension;
          s.trims = s.catches + 1;
        }
        break;
      case C::climb:
        walker.spawn (s.running () ? car.path
                                   : platform (car.top, -car.forward),
                      car.forward);
        session ().settle_camera (surface ());
        m_teleport_cut = true;
        break;
      case C::clip:
        s.cradle = true;
        m_teleport_cut = true;
        break;
      case C::steady:
        if (car.in_green ()) {
          ++s.catches;
          car.idle = {};
        }
        break;
      case C::board:
        s.boarded = true;
        m_teleport_cut = true;
        break;
      case C::step_out:
        s.boarded = false;
        walker.spawn (platform (car.top, -car.forward), car.forward);
        session ().settle_camera (surface ());
        m_teleport_cut = true;
        break;
      case C::serve:
        car.supper = dt;
        m_phone.remember ("Supper across the valley with Oskars");
        m_teleport_cut = true;
        break;
      case C::leave:
        walker.spawn (platform (car.bottom, car.forward), car.forward);
        session ().settle_camera (surface ());
        s.boarded = false;
        car.pressed = false;
        m_teleport_cut = true;
        return false;
      case C::none:
        break;
      }
    }
    car.pressed = false;
    // Only the rider advances unattended ratchets. Show that clock, not
    // an estimate based on when a peer last received a snapshot.
    car.countdown[0] = '\0';
    const auto count = [&] (const char* what, seconds_t left) {
      std::snprintf (car.countdown,
                     sizeof car.countdown,
                     "%s  /  %d s",
                     what,
                     int (std::ceil (seconds_value (left))));
    };
    if (s.cradle && !s.repaired () && car.idle < cable::relief) {
      const bool drum = !at_drum && s.pulls <= s.catches;
      const bool motor = !at_motor && s.trims <= s.catches;
      if (drum || motor)
        count (drum && motor ? "Oskars  /  Wind + tighten"
               : drum        ? "Oskars  /  Wind"
                             : "Oskars  /  Tighten",
               cable::relief - car.idle);
    } else if (s.boarded && ready && s.crossing == seconds_t {})
      count ("Stay aboard", cable::departure - car.waiting);
    if (!car.mounted ())
      return false;
    if (car.supper > seconds_t {})
      car.supper += dt;
    const auto side = (car.seat % 2 ? 1.f : -1.f) * u::m;
    const auto row = (car.seat / 2 ? 1.f : -1.f) * u::m;
    const auto feet =
      car.supper > seconds_t {}
        ? car.bottom + as_move (along (car.forward, 6.f * u::m + row * .6f) +
                                along (car.right, side * 1.2f))
      : s.cradle
        ? car.trolley ()
        : car.cabin () +
            as_move (displacement (car.cabin_axes ().transform_vector (Vec3 (
              .54f * meters_value (side), 0, .48f * meters_value (row)))));
    walker.spawn (feet,
                  car.supper > seconds_t {}
                    ? unit_direction (direction_value (car.right) *
                                      (car.seat % 2 ? -1.f : 1.f))
                    : car.forward);
    return true;
  }

  void CableCar::compose (FrameViewInput& input) const {
    // Revisit one autumn evening without moving the shared world's clock.
    const auto progress =
      seconds_value (line.crossing) / seconds_value (line.duration);
    input.sky = Almanac ().at (
      clock_time (16.4 + (line.repaired () ? .6 : 0.) + .8 * progress));
    const bool visiting = meeting > seconds_t {};
    if (!mounted () && !visiting)
      return;
    auto& eye = input.selected_camera;
    const bool eating = supper > seconds_t {};
    const auto aim =
      visiting ? top + as_move (along (cable::up, 1.51f * u::m) -
                                along (right, 2.35f * u::m) -
                                along (forward, 3.1f * u::m))
      : eating ? bottom + as_move (along (forward, 6.f * u::m))
      : line.cradle
        ? trolley () -
            as_move (along (right, 2.1f * u::m * libm::sin (cradle_tilt ())))
        : cabin () - as_move (along (right, 2.8f * u::m * libm::sin (roll ())));
    const auto target = aim + as_move (along (cable::up, 1.15f * u::m));
    const auto drift = libm::sin (progress * PI * u::rad);
    const auto arc = libm::sin (line.crossing * (.16f * u::rad / u::s));
    const auto close = .5f + .5f * libm::cos ((line.crossing - 90.f * u::s) *
                                              (.15f * u::rad / u::s));
    const auto pan = libm::sin (swing * (.35f * u::rad / u::s));
    eye.position =
      target +
      as_move (
        along (right,
               (eating        ? 2.f - .55f * pan
                : line.cradle ? 4.f + 1.5f * pan
                              : 7.f + 17.f * drift * (1.f - close)) *
                 u::m) +
        along (forward,
               (eating        ? -4.f
                : line.cradle ? -5.f
                              : -7.f + 12.f * progress + 5.f * drift * arc) *
                 u::m) +
        along (cable::up,
               (eating        ? 1.2f
                : line.cradle ? 1.f + .65f * pan
                              : 3.f + 2.f * drift - 5.f * close * drift) *
                 u::m));
    if (visiting)
      eye.position =
        target +
        as_move (along (right, (1.5f - .45f * pan) * u::m) -
                 along (forward, 3.1f * u::m) + along (cable::up, .3f * u::m));
    eye.eye_residual = {};
    eye.forward =
      direction_of (quantity_cast<isq::displacement> (target - eye.position));
    eye.view = Mat4::look_at (
      position_value (eye.position), position_value (target), Vec3 (0, 1, 0));
    input.capture_field_of_view = 51.f * u::deg;
    input.reveal_player = true;
  }
}
