#include <moppe/game/hola_play.hh>
#include <moppe/game/water_slide.hh>

#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/model_mesh.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace moppe::game {
  unsigned HolaPlay::roll (unsigned faces) {
    luck = luck * 1664525u + 1013904223u;
    return (luck >> 16) % faces;
  }
}

namespace moppe::game::hola {
  namespace {
    using A = RigaAction;
    const auto up = unit_direction (Vec3 (0, 1, 0));
    // Seconds for the arrow to settle, the dice to land, a shower to
    // run before it turns itself off, and confetti to stay on stage.
    constexpr seconds_t spin_time = 3.2f * u::s, roll_time = 1.2f * u::s,
                        shower_time = 75.f * u::s, confetti_time = 90.f * u::s;

    enum class Kind : std::uint8_t {
      plunge,
      shower,
      clock,
      lounger,
      daybed,
      chair,
      stool,
      bench,
      stage,
      lantern,
      bar
    };

    // Fixture numbers are the Affordance's object. Benches line the
    // back half of each yurt, twelve panels from the sixth.
    struct Range {
      Kind kind;
      unsigned first, count;
    };
    constexpr Range ranges[] {
      { Kind::plunge, 0, 2 },  { Kind::shower, 2, 4 },
      { Kind::clock, 6, 1 },   { Kind::lounger, 7, 3 },
      { Kind::daybed, 10, 6 }, { Kind::chair, 16, 11 },
      { Kind::stool, 27, 12 }, { Kind::bench, 39, 36 },
      { Kind::stage, 75, 1 },  { Kind::lantern, 76, 1 },
      { Kind::bar, 77, 1 },
    };
    constexpr unsigned fixture_count = 78;
    constexpr unsigned chairs = 11, bench_panels = 12, first_panel = 6;

    struct Fixture {
      Kind kind;
      unsigned slot;
      // What the pointer picks and the hands reach for.
      position_t part;
      meters_t radius, reach;
      position_t stance;
      // Seats and beds: where the body rests and which way it faces.
      position_t rest;
      direction_t facing;
      // The yurt around a bench; the pointer only finds it inside.
      std::optional<RigaFrame> room;
    };

    displacement_t at (int x, int y, int z) {
      return displacement (x * mm, y * mm, z * mm);
    }

    RigaFrame turned (const RigaFrame& f, radians_t angle) {
      return { f.at,
               unit_direction (
                 direction_value (f.across ()) * libm::sin (angle) +
                 direction_value (f.forward) * libm::cos (angle)) };
    }

    RigaFrame stage_frame (const HolaSite& site) {
      return { site.plot.world (at (stage[0], 0, stage[1])),
               site.plot.forward };
    }

    // The chairs run from one end of the arc to the other.
    RigaFrame chair_frame (const HolaSite& site, unsigned i) {
      return turned (stage_frame (site), (int (i) - 5) * turn);
    }

    std::pair<int, int> stool_at (unsigned i) {
      const int side = i < 6 ? -1 : 1;
      return { stool_x + stool_step * int (i % 6), table[1] + side * stool_z };
    }

    Fixture fixture (const HolaSite& site, unsigned n) {
      Kind kind = Kind::bar;
      unsigned slot = 0;
      for (const auto& r : ranges)
        if (n >= r.first && n < r.first + r.count) {
          kind = r.kind;
          slot = n - r.first;
        }
      const auto& plot = site.plot;
      const auto p = [&] (int x, int y, int z) {
        return plot.world (at (x, y, z));
      };
      Fixture f { .kind = kind,
                  .slot = slot,
                  .part = plot.at,
                  .radius = .5f * u::m,
                  .reach = 1.3f * u::m,
                  .stance = plot.at,
                  .rest = plot.at,
                  .facing = plot.forward };
      switch (kind) {
      case Kind::plunge: {
        const int x = pools[slot];
        f.part = p (x, 950, -6700);
        f.radius = .9f * u::m;
        f.reach = 1.55f * u::m;
        f.stance = p (x, platform, -5840);
        f.rest = p (x, 200, -8450);
        break;
      }
      case Kind::shower: {
        const int x = showers[slot];
        f.part = p (x, 1700, -820);
        f.radius = .62f * u::m;
        f.stance = p (x, 100, -560);
        break;
      }
      case Kind::clock:
        f.part = p (clock[0], clock_face, clock[1]);
        f.radius = .45f * u::m;
        f.reach = 1.75f * u::m;
        f.stance = p (clock[0], 95, clock[1] + 880);
        break;
      case Kind::lounger: {
        const int x = loungers[slot];
        f.part = p (x, 800, lounger_z);
        f.radius = .85f * u::m;
        f.reach = 1.6f * u::m;
        f.stance = p (x + 860, 0, lounger_z + 300);
        f.rest = p (x, 714, lounger_z + 100);
        break;
      }
      case Kind::daybed: {
        const int x = daybeds[slot];
        f.part = p (x, 520, daybed_z + 300);
        f.radius = 1.05f * u::m;
        f.reach = 1.6f * u::m;
        f.stance = p (x, 0, daybed_z + 1700);
        f.rest = p (x, 548, daybed_z + 100);
        break;
      }
      case Kind::chair: {
        const auto g = chair_frame (site, slot);
        f.part = g.world (at (0, 600, -circle_radius));
        f.stance = g.world (at (0, 0, 680 - circle_radius));
        f.rest = g.world (at (0, 100, 50 - circle_radius));
        f.facing = g.forward;
        break;
      }
      case Kind::stool: {
        const auto [x, z] = stool_at (slot);
        const int side = slot < 6 ? -1 : 1;
        f.part = p (x, 500, z);
        f.radius = .32f * u::m;
        f.reach = 1.2f * u::m;
        f.stance = p (x, 0, z + side * 620);
        f.rest = p (x, 16, z + side * 40);
        f.facing = side < 0 ? plot.forward : -plot.forward;
        break;
      }
      case Kind::bench: {
        const auto& tent = tents[slot / bench_panels];
        const auto room = site.room (slot / bench_panels);
        const auto panel = first_panel + slot % bench_panels;
        const auto g = turned (room, (panel + .5f) * turn);
        const int r = tent.radius;
        f.part = g.world (at (0, 600, r - 480));
        f.radius = .45f * u::m;
        f.stance = g.world (at (0, 160, r - 1450));
        f.rest = g.world (at (0, 171, r - 615));
        f.facing = -g.forward;
        f.room = room;
        break;
      }
      case Kind::stage:
        f.part = p (stage[0], 120, stage[1]);
        f.radius = 1.4f * u::m;
        f.reach = 1.9f * u::m;
        f.stance = p (stage[0], 100, stage[1] + 450);
        break;
      case Kind::lantern:
        f.part = p (lantern[0], 1250, lantern[1]);
        f.radius = .75f * u::m;
        f.reach = 1.6f * u::m;
        f.stance = p (lantern[0], 0, lantern[1] + 1150);
        break;
      case Kind::bar:
        f.part = p (bar[0], 1000, bar[1]);
        f.radius = .9f * u::m;
        f.reach = 1.5f * u::m;
        f.stance = p (bar[0], 0, bar[1] + 1000);
        break;
      }
      return f;
    }

    // A plunge seats three, side by side on the bottom step.
    constexpr std::array pool_slots { 0, -560, 560 };
    position_t pool_seat (const HolaSite& site, unsigned pool, unsigned i) {
      return site.plot.world (at (pools[pool] + pool_slots[i], 200, -8450));
    }

    bool seat_taken (const Surroundings& around,
                     const HolaSite& site,
                     const Fixture& f,
                     unsigned* free_slot = nullptr) {
      if (f.kind != Kind::plunge)
        return riga::occupied (around, f.rest);
      for (unsigned i = 0; i < pool_slots.size (); ++i)
        if (!riga::occupied (around, pool_seat (site, f.slot, i))) {
          if (free_slot)
            *free_slot = i;
          return false;
        }
      return true;
    }

    Affordance use (A action, unsigned n, Button button = Button::use) {
      return { .verb = Affordance::Verb::visit_riga,
               .button = button,
               .object = n,
               .activity = action };
    }

    // Use first, then fire. The dial lists them in the same order.
    template <class Add>
    void uses_of (const Fixture& f,
                  unsigned n,
                  const HolaPlay& play,
                  const Surroundings& around,
                  const HolaSite& site,
                  Add&& add) {
      const auto seat = [&] {
        if (!seat_taken (around, site, f))
          add (use (f.kind == Kind::lounger || f.kind == Kind::daybed
                      ? A::lounge
                      : A::perch,
                    n));
      };
      switch (f.kind) {
      case Kind::plunge:
        if (!seat_taken (around, site, f)) {
          add (use (A::dip, n));
          add (use (A::cannonball, n, Button::fire));
        }
        break;
      case Kind::shower: {
        const auto& s = play.showers[f.slot];
        if (s.on) {
          add (use (A::shower_off, n));
          add (use (s.cold ? A::warm_shower : A::cold_shower, n, Button::fire));
        } else {
          add (use (A::warm_shower, n));
          add (use (A::cold_shower, n, Button::fire));
        }
        break;
      }
      case Kind::clock:
        add (use (A::stopwatch, n));
        if (!play.timing && play.kept > seconds_t {})
          add (use (A::reset_watch, n, Button::fire));
        break;
      case Kind::lounger:
      case Kind::daybed:
      case Kind::bench:
        seat ();
        break;
      case Kind::chair:
        seat ();
        add (use (A::spin, n, Button::fire));
        break;
      case Kind::stool:
        seat ();
        add (use (A::dice, n, Button::fire));
        break;
      case Kind::stage:
        add (use (A::spin, n));
        add (use (A::confetti, n, Button::fire));
        break;
      case Kind::lantern:
        add (use (A::lantern, n));
        break;
      case Kind::bar:
        add (use (A::tea, n));
        add (use (A::lemonade, n, Button::fire));
        break;
      }
    }

    meters_t gap (position_t p, position_t feet, plan_extent_t period) {
      const auto to = terrain::nearest_image (p, feet, period) - feet;
      return (to - displacement (Vec3 (0, .72f, 0))).magnitude ();
    }

    bool inside (const RigaFrame& room,
                 int radius,
                 position_t p,
                 plan_extent_t period) {
      const auto local = room.local (p, period);
      return length (plan (local)) < (radius - 150) * mm &&
             abs (y_of (local)) < 1.6f * u::m;
    }

    seconds_t since (play_time_t now, play_time_t then) {
      return seconds_between (now, then);
    }

    bool never (play_time_t then) {
      return then < play_time (-50.);
    }

    radians_t arrow_angle (const HolaPlay& play, play_time_t now) {
      const auto toward = [] (unsigned chair) {
        return (int (chair) - 5) * turn;
      };
      const auto t = since (now, play.spun);
      if (never (play.spun))
        return toward (5);
      const auto end = toward (play.chosen);
      if (t >= spin_time)
        return end;
      const auto start = toward (play.before);
      auto travel = end - start;
      while (travel < radians_t {})
        travel += 6.2831853f * u::rad;
      travel += 4 * 6.2831853f * u::rad;
      const auto left = 1.f - scalar_value (t / spin_time);
      return end - travel * (left * left * left);
    }
  }

  bool owns (RigaAction a) {
    return a >= A::dip;
  }

  bool offer (Affordances& list,
              const GameLogicState& logic,
              const Surroundings& around,
              const HolaSite& site,
              position_t feet,
              plan_extent_t period) {
    if (site.plot.local (feet, period).magnitude () > 40.f * u::m)
      return false;
    std::optional<unsigned> nearest;
    auto best = 100.f * u::m;
    for (unsigned n = 0; n < fixture_count; ++n) {
      const auto f = fixture (site, n);
      const auto d = gap (f.part, feet, period);
      if (d >= f.reach || d >= best)
        continue;
      if (f.room &&
          !inside (*f.room, tents[f.slot / bench_panels].radius, feet, period))
        continue;
      bool any = false;
      uses_of (f, n, logic.m_riga.hola, around, site, [&] (const Affordance&) {
        any = true;
      });
      if (any) {
        best = d;
        nearest = n;
      }
    }
    if (!nearest)
      return false;
    uses_of (fixture (site, *nearest),
             *nearest,
             logic.m_riga.hola,
             around,
             site,
             [&] (const Affordance& a) { list.offer (a); });
    return true;
  }

  bool resting_offer (Affordances& list,
                      const GameLogicState& logic,
                      const HolaSite& site,
                      plan_extent_t period) {
    const auto& camp = logic.m_camp;
    if (!camp.resting || camp.place_rest.kind != PlaceRest::Kind::bench)
      return false;
    const auto here = camp.place_rest.seat;
    const auto at = [&] (position_t p) {
      return (terrain::nearest_image (p, here, period) - here).magnitude () <
             .1f * u::m;
    };
    for (unsigned pool = 0; pool < std::size (pools); ++pool)
      for (unsigned i = 0; i < pool_slots.size (); ++i)
        if (at (pool_seat (site, pool, i))) {
          if (!water_park::riding (logic))
            list.offer (use (A::splash, pool, Button::fire));
          return true;
        }
    for (const auto& r : ranges) {
      if (r.kind != Kind::chair && r.kind != Kind::stool)
        continue;
      for (unsigned n = r.first; n < r.first + r.count; ++n)
        if (at (fixture (site, n).rest)) {
          list.offer (
            use (r.kind == Kind::chair ? A::spin : A::dice, n, Button::fire));
          return true;
        }
    }
    return false;
  }

  void targets (const GameSession& session,
                const Surroundings& around,
                const HolaSite& site,
                position_t eye,
                meters_t range,
                plan_extent_t period,
                riga::Pick pick) {
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, eye, period);
    };
    if ((near (site.plot.at) - eye).magnitude () > range + 40.f * u::m)
      return;
    const auto feet = session.walker ().position ();
    for (unsigned n = 0; n < fixture_count; ++n) {
      const auto f = fixture (site, n);
      const auto part = near (f.part);
      if ((part - eye).magnitude () > range + f.radius)
        continue;
      // A yurt's roof hides its benches until the walker goes in, as
      // at Fukušima. The terrace roof hides its daybeds from afar.
      if (f.room &&
          !inside (*f.room, tents[f.slot / bench_panels].radius, feet, period))
        continue;
      if (f.kind == Kind::daybed && f.slot < 3 &&
          gap (f.part, feet, period) > 7.f * u::m)
        continue;
      std::optional<Affordance> first;
      const auto& play = session.logic ().m_riga.hola;
      uses_of (f, n, play, around, site, [&] (const Affordance& a) {
        if (!first)
          first = a;
      });
      if (first)
        pick (part, near (f.stance), f.radius, *first);
    }
  }

  std::vector<Affordance> uses (const GameLogicState& logic,
                                const Surroundings& around,
                                const HolaSite& site,
                                const Affordance& a) {
    std::vector<Affordance> all;
    if (a.verb != Affordance::Verb::visit_riga || !owns (a.activity) ||
        a.object >= fixture_count)
      return all;
    uses_of (fixture (site, a.object),
             a.object,
             logic.m_riga.hola,
             around,
             site,
             [&] (const Affordance& u) { all.push_back (u); });
    return all;
  }

  const char* fixture_name (const Affordance& a) {
    if (a.activity == A::splash)
      return "Cold plunge";
    Kind kind = Kind::bar;
    for (const auto& r : ranges)
      if (a.object >= r.first && a.object < r.first + r.count)
        kind = r.kind;
    switch (kind) {
    case Kind::plunge:
      return "Cold plunge";
    case Kind::shower:
      return "Shower";
    case Kind::clock:
      return "Stopwatch";
    case Kind::lounger:
      return "Hanging lounger";
    case Kind::daybed:
      return "Daybed";
    case Kind::chair:
      return "Circle seat";
    case Kind::stool:
      return "Long table";
    case Kind::bench:
      return "Yurt bench";
    case Kind::stage:
      return "Stage";
    case Kind::lantern:
      return "Stone lantern";
    case Kind::bar:
      return "Tea bar";
    }
    return "Hola Sauna";
  }

  void perform (GameSession& session,
                const Surroundings& around,
                const HolaSite& site,
                const Affordance& a,
                position_t feet,
                plan_extent_t period) {
    auto& logic = session.logic ();
    auto& play = logic.m_riga.hola;
    const auto now = logic.m_total_time;
    play.luck ^=
      std::uint32_t (seconds_value (since (now, play_time (0.))) * 977.f);
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, feet, period);
    };
    const auto f = fixture (site, a.object);
    switch (a.activity) {
    case A::dip:
    case A::cannonball: {
      unsigned slot = 0;
      seat_taken (around, site, f, &slot);
      sit_bench (session,
                 { .seat = near (pool_seat (site, f.slot, slot)),
                   .forward = site.plot.forward,
                   .return_spot = feet });
      play.pool = std::uint8_t (f.slot);
      play.cannonball = a.activity == A::cannonball;
      play.splashed = play.dipped = now;
      break;
    }
    case A::splash:
      play.pool = std::uint8_t (a.object);
      play.cannonball = false;
      play.splashed = now;
      break;
    case A::warm_shower:
    case A::cold_shower: {
      auto& s = play.showers[f.slot];
      if (!s.on)
        s.since = now;
      s.on = true;
      s.cold = a.activity == A::cold_shower;
      break;
    }
    case A::shower_off:
      play.showers[f.slot] = { .since = now };
      break;
    case A::lounge:
      rest_shelter (
        session,
        { .seat = near (f.rest), .forward = f.facing, .return_spot = feet });
      break;
    case A::perch:
      sit_bench (
        session,
        { .seat = near (f.rest), .forward = f.facing, .return_spot = feet });
      break;
    case A::spin:
      // Finish a spin in progress where it was heading.
      play.before = play.chosen;
      play.chosen = std::uint8_t (play.roll (chairs));
      play.spun = now;
      break;
    case A::confetti:
      play.confetti = now;
      break;
    case A::lantern:
      play.lantern = !play.lantern;
      play.lit = now;
      break;
    case A::tea:
    case A::lemonade:
      play.iced = a.activity == A::lemonade;
      play.poured = now;
      break;
    case A::dice:
      play.dice = { std::uint8_t (1 + play.roll (6)),
                    std::uint8_t (1 + play.roll (6)) };
      play.place = std::uint8_t (f.slot);
      play.rolled = now;
      break;
    case A::stopwatch:
      if (play.timing)
        play.kept += seconds_between (now, play.started);
      else
        play.started = now;
      play.timing = !play.timing;
      break;
    case A::reset_watch:
      play.kept = {};
      break;
    default:
      break;
    }
  }

  void step (RigaPlay& riga, play_time_t now) {
    // Nobody stands under a shower for ever. Save the water.
    for (auto& s : riga.hola.showers)
      if (s.on && since (now, s.since) > shower_time)
        s = { .since = now };
  }

  std::string
  label (const RigaPlay& riga, const Affordance& a, play_time_t now) {
    const auto& play = riga.hola;
    const auto seconds = [] (seconds_t t) {
      char text[32];
      std::snprintf (text, sizeof text, "%.1f s", seconds_value (t));
      return std::string (text);
    };
    const auto f = a.object;
    const auto kind = [&] {
      for (const auto& r : ranges)
        if (f >= r.first && f < r.first + r.count)
          return r.kind;
      return Kind::bar;
    };
    switch (a.activity) {
    case A::dip:
      return f == 0 ? "Ride the Coral Comet" : "Ride the Blue Lagoon";
    case A::cannonball:
      return f == 0 ? "Rocket Rush cannonball" : "Lime Lightning cannonball";
    case A::splash:
      return "Splash  ·  " +
             std::to_string (int (seconds_value (since (now, play.dipped)))) +
             " s in the cold water";
    case A::warm_shower:
      return play.showers[f - ranges[1].first].on ? "Make it warm"
                                                  : "Warm shower";
    case A::cold_shower:
      return play.showers[f - ranges[1].first].on ? "Make it icy"
                                                  : "Ice-cold shower";
    case A::shower_off:
      return "Turn off the shower";
    case A::lounge:
      return kind () == Kind::daybed ? "Nap on the daybed"
                                     : "Lie in the hanging lounger";
    case A::perch:
      return kind () == Kind::chair   ? "Sit in the circle"
             : kind () == Kind::stool ? "Sit at the long table"
                                      : "Sit on the bench";
    case A::spin: {
      const auto t = since (now, play.spun);
      if (never (play.spun))
        return "Spin the arrow";
      if (t < spin_time)
        return "Spinning…";
      return "Spin again  ·  the glowing seat is it";
    }
    case A::confetti:
      return "Throw confetti";
    case A::lantern:
      return play.lantern ? "Put out the lantern" : "Light the lantern";
    case A::tea:
      return "Pour herbal tea";
    case A::lemonade:
      return "Pour iced lemonade";
    case A::dice: {
      const auto t = since (now, play.rolled);
      if (never (play.rolled))
        return "Roll the dice";
      if (t < roll_time)
        return "Rolling…";
      return "Roll again  ·  " + std::to_string (play.dice[0]) + " + " +
             std::to_string (play.dice[1]) + " = " +
             std::to_string (play.dice[0] + play.dice[1]);
    }
    case A::stopwatch: {
      const auto t =
        play.kept + (play.timing ? since (now, play.started) : seconds_t {});
      if (play.timing)
        return "Stop the stopwatch  ·  " + seconds (t);
      if (t > seconds_t {})
        return "Start again  ·  " + seconds (t);
      return "Start the stopwatch";
    }
    case A::reset_watch:
      return "Reset the stopwatch";
    default:
      return {};
    }
  }
}

namespace moppe::game::hola {
  namespace {
    auto fract (auto x) {
      return x - std::floor (x);
    }

    // Every ring is the same cached torus, scaled and laid flat.
    void ring (render::DrawList& dl,
               displacement_t centre,
               meters_t radius,
               scale_factor_t thickness = 1.f * scale_factor[one]) {
      dl.push ();
      dl.translate (centre);
      dl.rotate (PI * .5f * u::rad, 1, 0, 0);
      dl.scale (meters_value (radius),
                meters_value (radius),
                thickness.numerical_value_in (one));
      dl.torus (.022f, 1.f, 5, 28);
      dl.pop ();
    }

    void blob (render::DrawList& dl,
               displacement_t centre,
               meters_t radius,
               Vec3 stretch = Vec3 (1, 1, 1)) {
      dl.push ();
      dl.translate (centre);
      dl.scale (stretch * meters_value (radius));
      dl.sphere (1.f, 6, 4);
      dl.pop ();
    }

    void
    shower_water (render::DrawList& dl, const HolaPlay& play, play_time_t now) {
      dl.lit (true);
      dl.material (.01f, .18f, .63f);
      for (unsigned i = 0; i < play.showers.size (); ++i) {
        const auto& s = play.showers[i];
        if (!s.on)
          continue;
        const auto t = seconds_value (since (now, s.since));
        dl.color (s.cold ? DisplayColor (.5f, .86f, 1.f)
                         : DisplayColor (1.f, .97f, .9f));
        const auto head = at (showers[i], shower_head - 40, shower_z);
        for (int k = 0; k < 120; ++k) {
          const auto fall = fract (t * 1.3f + k * .618034f);
          // The first drops have only just left the rose.
          if (fall * .75f > t)
            continue;
          const auto angle = k * 2.39996f;
          const auto spread = .03f + (.14f + .03f * (k % 3)) * fall;
          blob (dl,
                head + displacement (Vec3 (spread * std::cos (angle),
                                           -2.2f * fall * (.6f + .4f * fall),
                                           spread * std::sin (angle))),
                .013f * u::m,
                Vec3 (1, 5.f, 1));
        }
        for (int k = 0; k < 2; ++k) {
          const auto grow = fract (t * 1.1f + k * .5f);
          ring (dl,
                at (showers[i], 112, shower_z),
                (.1f + .32f * grow) * u::m,
                .7f * scale_factor[one]);
        }
      }
    }

    // A crown of drops and rings on the water, bigger for a cannonball.
    void plunge (render::DrawList& dl,
                 const HolaPlay& play,
                 const Camp& camp,
                 const HolaSite& site,
                 play_time_t now,
                 plan_extent_t period) {
      const auto delay = play.splashed == play.dipped
                           ? water_park::landing (play.cannonball)
                           : seconds_t {};
      const auto t = seconds_value (since (now, play.splashed) - delay);
      if (t < 0.f)
        return;
      const auto x = pools[play.pool];
      const auto water = water_line * .001f + .006f;
      dl.lit (true);
      dl.material (.01f, .12f, .5f);
      if (!never (play.splashed) && t < 2.2f) {
        const bool big = play.cannonball;
        dl.color (.82f, .95f, 1.f);
        const int drops = big ? 140 : 50;
        // Slower than life, so the whole crown stays in the picture.
        constexpr auto fall = 3.6f;
        for (int k = 0; k < drops; ++k) {
          const auto angle = k * 2.39996f;
          const auto lift =
            (big ? 3.4f : 1.6f) + (big ? 2.4f : .9f) * fract (k * .37f);
          const auto out = (big ? .45f : .25f) + .6f * fract (k * .71f);
          const auto y = lift * t - fall * t * t;
          if (y < 0.f)
            continue;
          blob (dl,
                at (x, 0, -8300) +
                  displacement (Vec3 (out * t * std::cos (angle),
                                      water + y,
                                      out * t * std::sin (angle))),
                (big ? .03f : .02f) * u::m);
        }
        dl.color (.9f, .98f, 1.f);
        for (int k = 0; k < 3; ++k) {
          const auto age = t - .22f * k;
          if (age < 0.f)
            continue;
          const auto radius = .22f + (big ? .75f : .5f) * age;
          if (radius < 1.08f)
            ring (dl,
                  at (x, 0, -8300) + displacement (Vec3 (0, water, 0)),
                  radius * u::m,
                  (1.6f - age * .6f) * scale_factor[one]);
        }
      }
      // Ripples around a bather sitting in either plunge.
      if (!camp.resting || camp.place_rest.kind != PlaceRest::Kind::bench)
        return;
      const auto local = site.plot.local (camp.place_rest.seat, period);
      for (unsigned pool = 0; pool < std::size (pools); ++pool) {
        const auto centre = at (pools[pool], 200, -8450);
        if (length (plan (local - centre)) > 1.f * u::m ||
            abs (y_of (local) - y_of (centre)) > .1f * u::m)
          continue;
        dl.color (.86f, .97f, 1.f);
        const auto torso = displacement (
          x_of (local), (water + .001f) * u::m, z_of (local) + .1f * u::m);
        const auto t = seconds_value (since (now, play.dipped));
        for (int k = 0; k < 2; ++k)
          ring (dl,
                torso,
                (.26f + .3f * fract (t * .55f + k * .5f)) * u::m,
                .8f * scale_factor[one]);
      }
    }

    void
    stopwatch (render::DrawList& dl, const HolaPlay& play, play_time_t now) {
      const auto t =
        seconds_value (play.kept) +
        (play.timing ? seconds_value (since (now, play.started)) : 0.f);
      if (!play.timing && t <= 0.f)
        return;
      const auto angle = 6.2831853f * std::fmod (t, 60.f) / 60.f;
      const auto centre = at (clock[0], clock_face, clock[1] + 22);
      const auto tip =
        centre + displacement (Vec3 (
                   .285f * std::sin (angle), .285f * std::cos (angle), .004f));
      dl.lit (false);
      dl.color (1.f, .12f, .1f);
      dl.begin (render::Prim::Triangles);
      render::tube (dl,
                    position_t {} + quantity_cast<isq::position_vector> (
                                      centre - (tip - centre) * .18f),
                    position_t {} + quantity_cast<isq::position_vector> (tip),
                    .011f * u::m,
                    6);
      dl.end ();
      blob (dl, centre + displacement (Vec3 (0, 0, .01f)), .03f * u::m);
      dl.lit (true);
    }

    void
    stage_toys (render::DrawList& dl, const HolaPlay& play, play_time_t now) {
      // The arrow lies on the boards and points at the seat it chose.
      const auto heading = arrow_angle (play, now);
      dl.lit (true);
      dl.material (.05f, .45f, .1f);
      dl.push ();
      dl.translate (at (stage[0], 125, stage[1]));
      dl.rotate (heading, up);
      dl.color (1.f, .8f, .1f);
      dl.push ();
      dl.translate (displacement (Vec3 (0, 0, -.42f)));
      dl.scale (.11f, .04f, 1.5f);
      dl.cube (1.f * u::m);
      dl.pop ();
      dl.push ();
      dl.translate (displacement (Vec3 (0, 0, -1.12f)));
      dl.rotate (PI * u::rad, up);
      dl.scale (1.f, .2f, 1.f);
      dl.cone (.27f * u::m, .46f * u::m, 12, 1);
      dl.pop ();
      dl.color (.86f, .18f, .2f);
      dl.push ();
      dl.scale (1.f, .4f, 1.f);
      dl.sphere (.09f * u::m, 12, 6);
      dl.pop ();
      dl.pop ();

      const auto t = seconds_value (since (now, play.spun));
      if (!never (play.spun) && t >= seconds_value (spin_time)) {
        const auto a = (int (play.chosen) - 5) * turn;
        const auto r = circle_radius * .001f;
        const auto seat =
          at (stage[0], 0, stage[1]) +
          displacement (Vec3 (-r * libm::sin (a), .63f, -r * libm::cos (a)));
        const auto pulse = .5f + .5f * std::sin (t * 4.f);
        dl.lit (false);
        dl.color (1.f, .78f + .15f * pulse, .2f);
        ring (dl, seat, (.42f + .04f * pulse) * u::m, 2.f * scale_factor[one]);
        dl.color (1.f, .95f, .55f);
        blob (dl,
              seat + displacement (Vec3 (0, .85f + .06f * pulse, 0)),
              (.09f + .02f * pulse) * u::m);
        dl.lit (true);
      }

      const auto c = seconds_value (since (now, play.confetti));
      if (never (play.confetti) || c > seconds_value (confetti_time))
        return;
      constexpr DisplayColor colours[] { { 1.f, .3f, .45f },
                                         { .2f, .8f, .95f },
                                         { .99f, .84f, .18f },
                                         { .45f, .9f, .5f },
                                         { .72f, .42f, 1.f } };
      dl.material (.05f, .6f, .1f);
      render::DrawState flat;
      flat.cull = false;
      dl.state (flat);
      for (int k = 0; k < 240; ++k) {
        const auto angle = k * 2.39996f;
        const auto reach = .35f + 2.1f * fract (k * .37f);
        const auto height = 2.4f + 1.6f * fract (k * .71f);
        const auto r =
          reach * (1.f - std::exp (-2.f * c)) + .16f * std::sin (3.1f * c + k);
        const auto floor = r < stage_radius * .001f ? .106f : .012f;
        const auto air =
          .15f + height * (1.f - std::exp (-4.5f * c)) -
          (.3f + .16f * fract (k * .53f)) * std::max (0.f, c - .45f);
        const bool landed = air <= floor;
        dl.color (colours[k % 5]);
        dl.push ();
        dl.translate (at (stage[0], 0, stage[1]) +
                      displacement (Vec3 (r * std::cos (angle),
                                          std::max (air, floor),
                                          r * std::sin (angle))));
        dl.rotate (angle * u::rad, up);
        if (!landed)
          dl.rotate ((c * (5.f + k % 4) + k) * u::rad, 1, 0, 0);
        dl.scale (.075f, .004f, .055f);
        dl.cube (1.f * u::m);
        dl.pop ();
      }
      dl.state (render::DrawState {});
    }

    void drinks (render::DrawList& dl, const HolaPlay& play, play_time_t now) {
      const auto t = seconds_value (since (now, play.poured));
      if (never (play.poured) || t > 150.f)
        return;
      const auto grow = smoothstep (0.f, .35f, t);
      dl.push ();
      dl.translate (at (bar[0] + 280, 1000, bar[1] + 300));
      dl.scale (grow, grow, grow);
      dl.lit (true);
      const auto top = play.iced ? .17f : .1f;
      const auto radius = play.iced ? .045f : .05f;
      dl.material (0.f, .3f, .2f);
      // The lemonade shows through its glass.
      dl.color (play.iced ? DisplayColor (1.f, .88f, .32f)
                          : DisplayColor (.96f, .94f, .9f));
      dl.begin (render::Prim::Triangles);
      render::tube (dl,
                    position (Vec3 (0, 0, 0)),
                    position (Vec3 (0, top, 0)),
                    radius * u::m,
                    16);
      dl.end ();
      dl.color (play.iced ? DisplayColor (.98f, .86f, .25f)
                          : DisplayColor (.55f, .32f, .12f));
      blob (dl,
            displacement (Vec3 (0, top - .012f, 0)),
            radius * .96f * u::m,
            Vec3 (1, .08f, 1));
      if (play.iced) {
        dl.color (.88f, .95f, 1.f);
        for (int k = 0; k < 3; ++k) {
          dl.push ();
          dl.translate (displacement (
            Vec3 (.016f * (k - 1), top - .01f, .012f * (k % 2 ? 1 : -1))));
          dl.rotate ((.6f * k) * u::rad, up);
          dl.cube (.022f * u::m);
          dl.pop ();
        }
        dl.color (.62f, .86f, .18f);
        dl.push ();
        dl.translate (displacement (Vec3 (radius, top - .015f, 0)));
        dl.scale (.04f, .04f, .006f);
        dl.sphere (1.f, 10, 5);
        dl.pop ();
        dl.color (.95f, .2f, .22f);
        dl.begin (render::Prim::Triangles);
        render::tube (dl,
                      position (Vec3 (-.01f, .03f, 0)),
                      position (Vec3 (.025f, top + .07f, .01f)),
                      .005f * u::m,
                      6);
        dl.end ();
      } else {
        // Steam curls up off the tea and thins out.
        dl.lit (false);
        for (int k = 0; k < 7; ++k) {
          const auto rise = fract (t * .45f + k / 7.f);
          const auto shade = .92f - .25f * rise;
          dl.color (shade, shade, shade);
          blob (dl,
                displacement (Vec3 (.02f * std::sin (t * 2.f + k),
                                    top + .02f + .22f * rise,
                                    .015f * std::cos (t * 1.7f + k))),
                (.012f * (1.f - rise) + .004f) * u::m);
        }
      }
      dl.pop ();
    }

    void dice (render::DrawList& dl, const HolaPlay& play, play_time_t now) {
      if (never (play.rolled))
        return;
      const auto t = seconds_value (since (now, play.rolled));
      const auto [x, z] = stool_at (play.place);
      const int side = play.place < 6 ? -1 : 1;
      const meters_t edge = .13f * u::m, table_top = .81f * u::m;
      const auto size = meters_value (edge);
      constexpr int pips[7][6][2] {
        {},
        { { 0, 0 } },
        { { -1, -1 }, { 1, 1 } },
        { { -1, -1 }, { 0, 0 }, { 1, 1 } },
        { { -1, -1 }, { -1, 1 }, { 1, -1 }, { 1, 1 } },
        { { -1, -1 }, { -1, 1 }, { 0, 0 }, { 1, -1 }, { 1, 1 } },
        { { -1, -1 }, { -1, 0 }, { -1, 1 }, { 1, -1 }, { 1, 0 }, { 1, 1 } },
      };
      const auto landed = std::clamp (t / seconds_value (roll_time), 0.f, 1.f);
      for (int k = 0; k < 2; ++k) {
        // Beside the player's plate, clear of their own shoulders.
        const auto rest = Vec3 (x * .001f + (k ? .52f : .34f),
                                meters_value (table_top) + size * .5f,
                                table[1] * .001f + side * (.2f - .08f * k));
        const auto start = rest + Vec3 (0, .28f, side * .32f);
        const auto hop =
          std::abs (std::sin (landed * 3.f * PI)) * (1.f - landed) * .2f;
        dl.push ();
        dl.translate (
          displacement (start + (rest - start) * landed + Vec3 (0, hop, 0)));
        dl.rotate ((k ? .4f : -.3f) * u::rad, up);
        if (landed < 1.f)
          dl.rotate ((1.f - landed) * (9.f + 3.f * k) * u::rad,
                     Vec3 (.7f, .2f * k, .7f));
        dl.lit (true);
        dl.material (0.f, .35f, .25f);
        dl.color (.86f, .1f, .12f);
        dl.cube (edge);
        dl.color (.98f, .97f, .94f);
        const auto value = play.dice[k];
        for (int i = 0; i < value; ++i)
          blob (dl,
                displacement (Vec3 (pips[value][i][0] * size * .27f,
                                    size * .5f,
                                    pips[value][i][1] * size * .27f)),
                .011f * u::m,
                Vec3 (1, .35f, 1));
        dl.pop ();
      }
    }

    position_t flame (const HolaSite& site) {
      return site.plot.world (at (lantern[0], 1290, lantern[1]));
    }

    proportion_t burning (const HolaPlay& play, play_time_t now) {
      if (never (play.lit))
        return {};
      const auto t = seconds_value (since (now, play.lit));
      return (play.lantern ? smoothstep (0.f, 1.4f, t)
                           : 1.f - smoothstep (0.f, .9f, t)) *
             proportion[one];
    }
  }

  void furnishings (render::DrawList& dl,
                    const GameLogicState& logic,
                    const HolaSite& site,
                    plan_extent_t period) {
    const auto eye = dl.origin ();
    const auto origin = terrain::nearest_image (site.plot.at, eye, period);
    if ((origin - eye).magnitude () > 110.f * u::m)
      return;
    const auto& play = logic.m_riga.hola;
    const auto now = logic.m_total_time;
    dl.push ();
    dl.mult (model_mesh::body_frame (origin, site.plot.forward, up));
    shower_water (dl, play, now);
    plunge (dl, play, logic.m_camp, site, now, period);
    stopwatch (dl, play, now);
    stage_toys (dl, play, now);
    drinks (dl, play, now);
    dice (dl, play, now);
    dl.plain ();
    dl.pop ();
  }

  void illuminate (SceneLights& lights,
                   const FrameView& frame,
                   const GameLogicState& logic,
                   const HolaSite& site,
                   plan_extent_t period) {
    const auto burn = burning (logic.m_riga.hola, logic.m_total_time);
    if (burn > proportion_t {})
      lights.add_fire (
        frame,
        terrain::nearest_image (flame (site), frame.camera.position, period),
        burn,
        .9f * scale_factor[one]);
  }

  void effects (render::Renderer& renderer,
                const FrameView& frame,
                const GameLogicState& logic,
                const HolaSite& site,
                plan_extent_t period) {
    const auto& play = logic.m_riga.hola;
    const auto now = logic.m_total_time;
    const auto eye = frame.camera.position;
    const auto near = [&] (position_t p) {
      return terrain::nearest_image (p, eye, period);
    };
    if ((near (site.plot.at) - eye).magnitude () > 150.f * u::m)
      return;
    const auto burn = burning (play, now);
    if (burn > proportion_t {})
      draw_fire (renderer,
                 near (flame (site)),
                 eye,
                 burn,
                 frame.environment.time,
                 .6f * scale_factor[one]);
    // Two overlapping puffs keep a warm shower steaming.
    for (unsigned i = 0; i < play.showers.size (); ++i) {
      const auto& s = play.showers[i];
      if (!s.on || s.cold)
        continue;
      const auto t = seconds_value (since (now, s.since));
      const auto source =
        near (site.plot.world (at (showers[i], 1500, shower_z)));
      for (const auto lag : { 0.f * u::s, 2.45f * u::s })
        if (seconds_value (lag) <= t)
          draw_vapour (renderer,
                       Vapour::steam,
                       source,
                       eye,
                       site.plot.across (),
                       frame.lighting.daylight,
                       std::fmod (t - seconds_value (lag), 4.9f) * u::s);
    }
  }
}
