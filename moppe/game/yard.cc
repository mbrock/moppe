#include <moppe/game/yard.hh>

#include <moppe/game/game_session.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  bool YardDoor::moving () const {
    return open ? travel < 1.f * proportion[one] : travel > proportion_t {};
  }

  bool YardDoor::advance (seconds_t dt) {
    if (!moving ())
      return false;
    constexpr auto full = 1.f * proportion[one];
    const auto delta = scalar_value (dt / (.82f * u::s)) * full;
    travel = open ? std::min (full, travel + delta)
                  : std::max (proportion_t {}, travel - delta);
    return true;
  }

  SiteFrame YardDoor::swing (SiteFrame hinge, radians_t turn) const {
    return yard::turned (
      hinge, smoothstep (0, 1, travel.numerical_value_in (one)) * turn);
  }
}

namespace moppe::game::yard {
  namespace {
    constexpr auto mm = .001f * u::m;
    constexpr auto full = 1.f * proportion[one];
    constexpr auto uphill = -.067f * u::rad;
    constexpr auto steel = -.066f * u::rad;
    constexpr auto hoop = .049f * u::rad;

    struct Hinge {
      Door room;
      int x, z, width, height; // mm. Signed width runs along local Z.
      radians_t turn;
    };
    constexpr std::array hinges {
      Hinge { store, 2999, 1135, -1130, 2480, -1.82f * u::rad },
      Hinge { store, 2999, -1135, 1130, 2480, 1.82f * u::rad },
      Hinge { tunnel, -1540, -500, 1000, 2054, -1.70f * u::rad },
      Hinge { toilet, 636, 458, -916, 1982, -1.70f * u::rad },
    };

    displacement_t offset (int x, int y, int z) {
      return displacement (x * mm, y * mm, z * mm);
    }

    radians_t yaw (Door door) {
      return door == tunnel ? hoop : steel;
    }

    RigaFrame
    swung (const KalnaSite& k, const YardPlay& play, const Hinge& hinge) {
      auto f = room (k, hinge.room);
      f.at = f.world (offset (hinge.x, 0, hinge.z));
      return play.doors[hinge.room].swing (f, hinge.turn);
    }
  }

  RigaFrame turned (RigaFrame f, radians_t angle) {
    return { f.at,
             unit_direction (direction_value (f.across ()) * libm::sin (angle) +
                             direction_value (f.forward) * libm::cos (angle)) };
  }

  RigaFrame room (const KalnaSite& k, Door which) {
    return turned (which == store    ? k.container
                   : which == tunnel ? k.tunnel
                                     : k.toilet,
                   yaw (which));
  }

  RigaFrame platform (const KalnaSite& k) {
    return turned (k.platforms, uphill);
  }

  RigaFrame seat (const KalnaSite& k, unsigned i) {
    const auto at =
      [] (const RigaFrame& f, int x, int y, int z, radians_t angle = {}) {
        return turned ({ f.world (offset (x, y, z)), f.forward }, angle);
      };
    // PlaceRest anchors the feet .45 m below the seat surface.
    switch (i) {
    case 0:
      return { k.bench.at, k.bench.across () };
    case 1:
      return at (k.picnic, -747, -25, 135, -1.41f * u::rad);
    case 2:
      return at (k.picnic, 798, 27, -80, 1.73f * u::rad);
    case 3:
      return at (platform (k), -3830, 1901, -2000);
    case 4:
      return at (platform (k), -345, 1221, -3720);
    default:
      return at (k.rear_beds, -4075, -115, 81, .064f * u::rad);
    }
  }

  meters_t slide_height (meters_t x) {
    struct Point {
      int x, y;
    };
    static constexpr std::array<Point, 6> bed { {
      { -690, 1304 },
      { -420, 1290 },
      { -160, 1200 },
      { 1270, 290 },
      { 1620, 132 },
      { 1990, 110 },
    } };
    for (std::size_t i = 1; i < bed.size (); ++i) {
      const auto a = bed[i - 1], b = bed[i];
      if (x <= b.x * mm) {
        const auto t = std::clamp (
          scalar_value ((x - a.x * mm) / ((b.x - a.x) * mm)), 0.f, 1.f);
        return (a.y + (b.y - a.y) * t) * mm;
      }
    }
    return bed.back ().y * mm;
  }

  RigaFrame slide (const KalnaSite& k, seconds_t ride) {
    const auto deck = platform (k);
    // Settle on the lip, accelerate on the slope, coast along the runout
    // and finally put boots on the ground beyond its end.
    const auto t = seconds_value (ride);
    const auto descent = std::clamp ((t - .51f) / 1.31f, 0.f, 1.f);
    const auto down = descent * descent * (1.87f - .87f * descent);
    const auto rise = smoothstep (1.77f, 2.64f, t);
    const auto x = (-690.f + 2620.f * down + 674.f * rise) * mm;
    const auto y = slide_height (x) * (1.f - rise);
    return { deck.world (displacement (x, y, -1300 * mm)), deck.across () };
  }

  RigaFrame barrow (const KalnaSite& k, const YardPlay& play) {
    if (play.parked)
      return *play.parked;
    const auto f = room (k, store);
    return { f.world (offset (1270, 162, 0)), -f.across () };
  }

  radians_t pitch (const YardPlay& play) {
    return play.footing + (play.pushing ? .23f * u::rad : radians_t {});
  }

  RigaFrame handles (RigaFrame f, const YardPlay& play) {
    const auto angle = pitch (play);
    const auto c = libm::cos (angle), s = libm::sin (angle);
    const auto offset =
      displacement ({}, (375 * c + 1255 * s) * mm, (-1255 * c + 375 * s) * mm);
    return { wheel (f).world (offset), f.forward };
  }

  RigaFrame wheel (RigaFrame f) {
    return { f.world (offset (0, 195, 515)), f.forward };
  }

  RigaFrame leaf (const KalnaSite& k, const YardPlay& play, unsigned leaf) {
    const auto& h = hinges[leaf];
    return turned (swung (k, play, h), -yaw (h.room));
  }

  RigaFrame threshold (const KalnaSite& k, Door door) {
    const auto f = room (k, door);
    const int x = door == store ? 2999 : door == tunnel ? -1540 : 636;
    const int y = door == store ? 162 : door == tunnel ? 0 : 98;
    return { f.world (offset (x, y, 0)),
             door == tunnel ? -f.across () : f.across () };
  }

  bool in_swing (SiteFrame hinge,
                 meters_t width,
                 radians_t turn,
                 position_t point,
                 meters_t radius,
                 plan_extent_t period) {
    for (int i = 0; i <= 8; ++i) {
      const auto leaf = turned (hinge, turn * i / 8.f);
      const auto p = leaf.local (point, period);
      const auto z = std::clamp (
        z_of (p), std::min (meters_t {}, width), std::max (meters_t {}, width));
      const auto dx = x_of (p), dz = z_of (p) - z;
      if (dx * dx + dz * dz < radius * radius)
        return true;
    }
    return false;
  }

  bool clear (const KalnaSite& k,
              const YardPlay& play,
              Door door,
              position_t feet,
              plan_extent_t period) {
    const auto sill = threshold (k, door);
    // A cart left just outside the doorway can still be in the arc of
    // a moving leaf. Test the swing from latch to stop, not only the sill.
    const auto in_swing = [&] (position_t point, meters_t radius) {
      const auto near = sill.local (point, period);
      if (abs (x_of (near)) > 2.f * u::m || z_of (near) < -radius ||
          z_of (near) > 1.6f * u::m)
        return false;
      for (const auto& hinge : hinges) {
        if (hinge.room != door)
          continue;
        auto f = room (k, door);
        f.at = f.world (offset (hinge.x, 0, hinge.z));
        const auto width = hinge.width * mm;
        if (yard::in_swing (f, width, hinge.turn, point, radius, period))
          return true;
      }
      return false;
    };
    if (play.doors[door].open && in_swing (feet, 320 * mm))
      return false;
    const auto f = barrow (k, play);
    for (int z : { -680, -260, 100, 560 })
      if (in_swing (f.world (offset (0, 0, z)), 390 * mm))
        return false;
    return true;
  }

  void obstacles (mov::TrunkField& field,
                  std::uint64_t key,
                  const KalnaSite& k,
                  const YardPlay& play,
                  plan_extent_t period) {
    std::array<mov::SolidBox, 5> boxes;
    std::size_t count = 0;
    const auto block = [&] (const RigaFrame& f,
                            displacement_t centre,
                            meters_t w,
                            meters_t h,
                            meters_t d) {
      const auto at = f.world (centre);
      boxes[count++] = {
        .center = at_height (terrain::wrap (plan (at), period), y_of (at)),
        .x_axis = f.across (),
        .z_axis = f.forward,
        .half_extents = spatial_extent_in_metres (
          .5f * Vec3 (meters_value (w), meters_value (h), meters_value (d))),
      };
    };
    for (const auto& hinge : hinges)
      block (swung (k, play, hinge),
             offset (0, hinge.height / 2, hinge.width / 2),
             64 * mm,
             hinge.height * mm,
             std::abs (hinge.width) * mm);
    if (!play.pushing)
      block (
        barrow (k, play), offset (0, 330, -25), 644 * mm, 660 * mm, 1250 * mm);
    field.set_tile_boxes (key, std::span (boxes).first (count));
  }

  void take (GameSession& s, const KalnaSite& k, plan_extent_t period) {
    auto& play = s.logic ().m_riga.yard;
    auto f = barrow (k, play);
    f.at = terrain::nearest_image (f.at, s.walker ().position (), period);
    play.pushing = true;
    play.pulling_out = !play.parked;
    play.parked = f;
    s.walker ().spawn (f.world (displacement ({}, {}, -stance)), f.forward);
  }

  void park (YardPlay& play) {
    play.pushing = false;
    play.pulling_out = false;
  }

  void start_slide (GameSession& s, const KalnaSite& k, plan_extent_t period) {
    auto& play = s.logic ().m_riga.yard;
    play.sliding = true;
    play.ride = {};
    auto lip = slide (k, {});
    lip.at = terrain::nearest_image (lip.at, s.walker ().position (), period);
    s.walker ().spawn (lip.at, lip.forward);
  }

  void step (GameSession& s,
             const Surroundings& around,
             InputFrame& input,
             seconds_t dt) {
    auto& logic = s.logic ();
    auto& play = logic.m_riga.yard;
    const auto period =
      around.places ? around.places->period : plan_extent_t {};
    if (!around.riga || !around.riga->kalna)
      return;
    const auto& k = *around.riga->kalna;
    for (auto& door : play.doors)
      door.advance (dt);
    sand::step (logic.m_sand, dt);
    if (logic.m_doing != Doing::on_foot () || logic.m_on_moon ||
        logic.m_camp.resting || logic.m_game_over) {
      if (logic.m_sand.active)
        sand::end (logic.m_sand);
      play.sliding = false;
      park (play);
      return;
    }
    if (play.sliding) {
      input = {};
      play.ride = std::min (ride_time, play.ride + dt);
      const auto pose = slide (k, play.ride);
      const auto at =
        terrain::nearest_image (pose.at, s.walker ().position (), period);
      s.walker ().spawn (at, pose.forward);
      play.sliding = play.ride < ride_time;
    }
    if (logic.m_sand.active)
      input = {};
    if (!play.pushing)
      return;
    // Keep both hands on the handles. Back a parked wheelbarrow out
    // until the wheel clears the jamb, yielding to any steering input.
    input.run = false;
    input.boost = {};
    if (play.pulling_out) {
      const auto p = room (k, store).local (s.walker ().position (), period);
      if (x_of (p) > 5680 * mm || abs (input_value (input.drive)) > .1f ||
          abs (input_value (input.turn)) > .1f ||
          abs (input.look_yaw) > .005f * u::rad)
        play.pulling_out = false;
      else
        input.drive = -.9f * control_signal[one];
    }
    const auto limit = 2.2f * u::rad / u::s * dt;
    input.look_yaw = std::clamp (
      input.look_yaw + limit * input_value (input.turn), -limit, limit);
    input.turn = {};
    if (input.drive > control_signal_t {})
      input.drive *= .64f;
  }

  void follow (GameSession& s, const WorldGround& ground, const KalnaSite& k) {
    auto& play = s.logic ().m_riga.yard;
    if (!play.pushing || !play.parked)
      return;
    auto& f = *play.parked;
    auto& walker = s.walker ();
    const auto feet = walker.position ();
    f.at = terrain::nearest_image (f.at, feet, ground.period ());
    if (walker.swimming () || (feet - f.at).magnitude () > 2.f * u::m) {
      park (play);
      return;
    }
    RigaFrame next { feet, walker.heading () };
    const auto want = next.world (displacement ({}, {}, stance));
    const auto shell = room (k, store);
    const auto support = [&] (position_t at) {
      const auto p = shell.local (at, ground.period ());
      if (abs (x_of (p)) < 3029 * mm && abs (z_of (p)) < 1162 * mm)
        return y_of (k.container.at) + 162 * mm;
      return y_of (ground.on_ground (plan (at)));
    };
    next.at = want;
    const auto tyre = support (wheel (next).at);
    const auto rest = support (next.world (offset (0, 0, -196)));
    // Keep the tyre on the ground through the lip of the container.
    // The rubber feet land 711 mm behind the axle once set down.
    next.at = at_height (plan (want), tyre);
    bool blocked =
      abs (tyre - y_of (f.at)) > 310 * mm || abs (tyre - rest) > 310 * mm;
    // The full tray, not just the walker's feet, has to fit. Sweep its
    // front and rear through each turn as well as over straight runs.
    for (int z : { -280, 300 }) {
      const auto old = f.world (offset (0, 490, z));
      const auto to = next.world (offset (0, 490, z));
      if ((to - old).magnitude () > .01f * mm &&
          ground.trunks.cast_mover (old, {}, {}, 319 * mm, to - old) < full)
        blocked = true;
    }
    if (blocked) {
      const auto last = f.world (displacement ({}, {}, -stance));
      walker.spawn (at_height (plan (last), support (last)), f.forward);
      return;
    }
    play.footing = std::atan2 (meters_value (rest - tyre), .711f) * u::rad;
    const auto distance = dot (next.forward, wheel (next).at - wheel (f).at);
    play.wheel =
      fmod (play.wheel + (distance / radius).numerical_value_in (one) * u::rad,
            2.f * PI * u::rad);
    f = next;
  }
}
