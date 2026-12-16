#include <moppe/game/fishing.hh>

#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace moppe::game {
  namespace fishing_parts {
    constexpr radians_t tau = 6.2831853f * u::rad;
    constexpr radians_t pi = 3.14159265f * u::rad;
    const direction_t world_up = unit_direction (Vec3 (0, 1, 0));
    const direction_t east = unit_direction (Vec3 (1, 0, 0));
    const direction_t north = unit_direction (Vec3 (0, 0, 1));

    // The rod, butt to tip, and how much of it is behind the hand.
    constexpr meters_t rod_length = 2.7f * u::m;
    constexpr meters_t rod_butt = 0.32f * u::m;
    // The fish are drawn larger than life, as the mushrooms are, so that
    // they show at the end of a line.
    constexpr scale_factor_t fish_drawn = 1.5f * scale_factor[one];

    // Of `a` and `b`, `t` of the way from one to the other: numbers,
    // lengths, places, or ways.
    template <typename V>
    V mix (V a, V b, proportion_t t) {
      return a + (b - a) * t.numerical_value_in (one);
    }

    // What moves a place by an offset (docs/typed-quantities.md).
    auto shift (const displacement_t& d) {
      return quantity_cast<isq::position_vector> (d);
    }

    // Seen from the side: the same with no rise or fall.
    template <typename V>
    V flat (V v) {
      v.numerical_value_ref_in (V::unit)[1] = 0.0f;
      return v;
    }

    // How far a straight offset reaches.
    meters_t length_of (const displacement_t& d) {
      return length (displacement_value (d)) * u::m;
    }

    // The way `v` points, or `otherwise` when it is too short to say.
    template <Quantity Q>
    direction_t unit_or (const Q& v, const direction_t& otherwise) {
      const Vec3& raw = v.numerical_value_ref_in (Q::unit);
      return length2 (raw) > 1e-8f ? unit_direction (normalized (raw))
                                   : otherwise;
    }

    // The way `v` points; it must have some length.
    template <Quantity Q>
    direction_t unit_of (const Q& v) {
      return unit_direction (normalized (v.numerical_value_ref_in (Q::unit)));
    }

    // `v` with its part along `way` taken out.
    template <Quantity Q>
    Q square_off (const Q& v, const direction_t& way) {
      const Vec3& raw = v.numerical_value_ref_in (Q::unit);
      return Q (raw - direction_value (way) * dot (raw, direction_value (way)),
                Q::reference);
    }

    proportion_t clamp_share (float x) {
      return (std::isfinite (x) ? std::clamp (x, 0.0f, 1.0f) : 0.0f) *
             proportion[one];
    }

    // The seed of a line's present chance at a fish.
    std::uint32_t chance (const Line& line) {
      return lattice_hash (line.casts, 0x6a09e667U, 0xf15U);
    }

    // A thin tube of `sides` faces through `points`.
    void strand (render::DrawList& dl,
                 const position_t* points,
                 int count,
                 meters_t radius,
                 int sides) {
      for (int i = 0; i + 1 < count; ++i) {
        const position_t a = points[i], b = points[i + 1];
        const direction_t axis = unit_or (b - a, world_up);
        // Square to the axis: across it from the up, or from the east
        // when it stands upright.
        const auto level = cross (axis, world_up);
        const direction_t u = length2 (level.numerical_value_in (one)) < 1e-6f
                                ? unit_of (cross (axis, east))
                                : unit_of (level);
        const direction_t v = quantity_cast<direction> (cross (axis, u));
        for (int s = 0; s < sides; ++s) {
          const radians_t t0 = tau * s / sides;
          const radians_t t1 = tau * (s + 1) / sides;
          const direction_t n0 = u * libm::cos (t0) + v * libm::sin (t0);
          const direction_t n1 = u * libm::cos (t1) + v * libm::sin (t1);
          const auto put = [&] (const position_t& p, const direction_t& n) {
            dl.normal (n);
            dl.vertex (p + shift (along (n, radius)));
          };
          put (a, n0);
          put (b, n0);
          put (b, n1);
          put (a, n0);
          put (b, n1);
          put (a, n1);
        }
      }
    }

    struct Course {
      meters_t above, radius;
      DisplayColor tint;
    };

    // Turn a profile around its local axis. Keep the circular seams
    // and end faces on the same rings as the surface.
    template <int sides>
    void lathe (render::DrawList& dl,
                position_t end,
                direction_t axis,
                direction_t right,
                std::span<const Course> profile) {
      const auto side = unit_of (cross (axis, right));
      const auto across = unit_of (cross (side, axis));
      struct Vertex {
        position_t p;
        direction_t normal;
      };
      std::array<Vertex, sides> last, row;
      std::array<direction_t, sides> rays;
      for (int j = 0; j < sides; ++j) {
        const auto angle = tau * j / sides;
        rays[j] =
          unit_of (across * libm::cos (angle) + side * libm::sin (angle));
      }
      for (int i = 0; i < int (std::size (profile)); ++i) {
        const auto& p = profile[i];
        const auto& a = profile[std::max (0, i - 1)];
        const auto& b =
          profile[std::min (int (std::size (profile)) - 1, i + 1)];
        const auto centre = end + shift (along (axis, p.above));
        for (int j = 0; j < sides; ++j) {
          const auto way = rays[j];
          const auto normal =
            along (way, b.above - a.above) - along (axis, b.radius - a.radius);
          row[j] = { centre + shift (along (way, p.radius)),
                     direction_of (normal) };
        }
        if (i) {
          dl.color (profile[i - 1].tint);
          const auto put = [&] (const Vertex& v) {
            dl.normal (v.normal);
            dl.vertex (v.p);
          };
          for (int j = 0; j < sides; ++j) {
            const auto next = (j + 1) % sides;
            if (a.radius > meters_t {}) {
              put (last[j]);
              put (last[next]);
              put (row[j]);
            }
            if (p.radius > meters_t {}) {
              put (row[j]);
              put (last[next]);
              put (row[next]);
            }
          }
        }
        last = row;
      }
    }

    // Turn the cork on its axis. A fine ochre lip separates the
    // red lacquer from the ivory belly. Keep the two high-contrast
    // bands legible from the bank, even when the pin is subpixel.
    void draw_float (render::DrawList& dl,
                     position_t end,
                     direction_t right,
                     seconds_t time,
                     proportion_t pull) {
      constexpr DisplayColor red (.94f, .18f, .073f);
      constexpr DisplayColor scarlet (1.f, .31f, .14f);
      constexpr DisplayColor bone (.98f, .914f, .69f);
      constexpr DisplayColor ink (.12f, .08f, .067f);
      constexpr DisplayColor lip (.97f, .64f, .21f);
      constexpr Course profile[] = {
        { -.047f * u::m, .002f * u::m, ink },
        { -.035f * u::m, .016f * u::m, bone },
        { -.017f * u::m, .041f * u::m, bone },
        { .004f * u::m, .054f * u::m, bone },
        { .021f * u::m, .058f * u::m, ink },
        { .025f * u::m, .058f * u::m, lip },
        { .029f * u::m, .058f * u::m, red },
        { .044f * u::m, .056f * u::m, red },
        { .063f * u::m, .046f * u::m, red },
        { .077f * u::m, .027f * u::m, red },
        { .082f * u::m, .015f * u::m, ink },
        { .085f * u::m, .011f * u::m, lip },
        { .09f * u::m, .009f * u::m, ink },
        { .112f * u::m, .006f * u::m, bone },
        { .125f * u::m, .006f * u::m, ink },
        { .133f * u::m, .006f * u::m, scarlet },
        { .166f * u::m, .007f * u::m, scarlet },
        { .171f * u::m, meters_t {}, scarlet },
      };
      const auto lean = .092f * std::sin (seconds_value (time) * 2.71f) +
                        .33f * pull.numerical_value_in (one);
      const auto axis = unit_of (world_up + right * lean);
      lathe<18> (dl, end, axis, right, profile);
    }

    struct Look {
      DisplayColor back, belly, fin;
      // Height of the body for its length, and how it is marked.
      proportion_t depth;
      bool bars = false;
      bool spots = false;
      bool pale_spots = false;
      bool sail = false;
    };

    // What each kind is called and looks like.
    struct FishKindRow {
      const char* name;
      Look look;
    };

    // By FishKind.
    constexpr FishKindRow fish_kinds[] = {
      { "perch",
        { { 0.33f, 0.40f, 0.16f },
          { 0.86f, 0.84f, 0.66f },
          { 0.85f, 0.38f, 0.12f },
          0.30f * proportion[one],
          true } },
      { "pike",
        { { 0.22f, 0.30f, 0.13f },
          { 0.82f, 0.80f, 0.62f },
          { 0.40f, 0.36f, 0.18f },
          0.17f * proportion[one],
          false,
          false,
          true } },
      { "roach",
        { { 0.30f, 0.36f, 0.38f },
          { 0.86f, 0.87f, 0.86f },
          { 0.80f, 0.25f, 0.16f },
          0.30f * proportion[one] } },
      { "brown trout",
        { { 0.40f, 0.33f, 0.16f },
          { 0.88f, 0.78f, 0.50f },
          { 0.45f, 0.36f, 0.20f },
          0.23f * proportion[one],
          false,
          true } },
      { "grayling",
        { { 0.36f, 0.38f, 0.40f },
          { 0.80f, 0.80f, 0.82f },
          { 0.45f, 0.30f, 0.40f },
          0.22f * proportion[one],
          false,
          true,
          false,
          true } },
      { "arctic char",
        { { 0.24f, 0.30f, 0.30f },
          { 0.92f, 0.42f, 0.18f },
          { 0.90f, 0.40f, 0.20f },
          0.22f * proportion[one],
          false,
          false,
          true } },
      { "herring",
        { { 0.20f, 0.34f, 0.42f },
          { 0.88f, 0.90f, 0.92f },
          { 0.60f, 0.66f, 0.70f },
          0.20f * proportion[one] } },
      { "cod",
        { { 0.42f, 0.38f, 0.22f },
          { 0.88f, 0.86f, 0.76f },
          { 0.45f, 0.40f, 0.26f },
          0.22f * proportion[one],
          false,
          true } },
    };
    static_assert (std::size (fish_kinds) == fish_kind_count);

    const Look& look_of (FishKind kind) {
      const std::size_t i = static_cast<std::size_t> (kind);
      return fish_kinds[i < std::size (fish_kinds) ? i : 0].look;
    }

    // Fried, a fish goes golden brown, and then black.
    DisplayColor cook (DisplayColor raw, quantity<doneness[one], float> done) {
      const DisplayColor golden (0.66f, 0.44f, 0.20f);
      const DisplayColor burnt (0.09f, 0.07f, 0.06f);
      const proportion_t brown =
        0.59f * clamp_share (done.numerical_value_in (one));
      const proportion_t charred =
        clamp_share (done.numerical_value_in (one) - 1.0f);
      const DisplayColor c = mix_display (
        raw, golden, brown.numerical_value_in (one) * blend_weight[one]);
      return mix_display (
        c, burnt, charred.numerical_value_in (one) * blend_weight[one]);
    }
  }

  const char* fish_name (FishKind kind) {
    const std::size_t i = static_cast<std::size_t> (kind);
    return fishing_parts::fish_kinds[i < std::size (fishing_parts::fish_kinds)
                                       ? i
                                       : 0]
      .name;
  }

  Fish fish_for (Waters waters, bool upland, std::uint32_t seed) {
    struct Odds {
      FishKind kind;
      probability_t weight;
      meters_t least, most;
    };
    static constexpr Odds still[] = {
      { FishKind::perch, 0.48f * probability[one], 0.14f * u::m, 0.36f * u::m },
      { FishKind::roach, 0.32f * probability[one], 0.12f * u::m, 0.27f * u::m },
      { FishKind::pike, 0.20f * probability[one], 0.40f * u::m, 0.95f * u::m },
    };
    static constexpr Odds cold[] = {
      { FishKind::arctic_char,
        0.55f * probability[one],
        0.18f * u::m,
        0.42f * u::m },
      { FishKind::brown_trout,
        0.25f * probability[one],
        0.20f * u::m,
        0.45f * u::m },
      { FishKind::perch, 0.20f * probability[one], 0.14f * u::m, 0.30f * u::m },
    };
    static constexpr Odds running[] = {
      { FishKind::brown_trout,
        0.50f * probability[one],
        0.18f * u::m,
        0.48f * u::m },
      { FishKind::grayling,
        0.38f * probability[one],
        0.20f * u::m,
        0.42f * u::m },
      { FishKind::perch, 0.12f * probability[one], 0.14f * u::m, 0.30f * u::m },
    };
    static constexpr Odds sea[] = {
      { FishKind::herring,
        0.45f * probability[one],
        0.15f * u::m,
        0.26f * u::m },
      { FishKind::perch, 0.30f * probability[one], 0.15f * u::m, 0.34f * u::m },
      { FishKind::cod, 0.25f * probability[one], 0.30f * u::m, 0.75f * u::m },
    };
    const Odds* odds = waters == Waters::running ? running
                       : waters == Waters::sea   ? sea
                       : upland                  ? cold
                                                 : still;
    probability_t pick = hash_lane (seed, 1) * probability[one];
    int i = 0;
    while (i < 2 && pick >= odds[i].weight) {
      pick -= odds[i].weight;
      ++i;
    }
    // Most are small; now and then a big one.
    const proportion_t size =
      std::pow (hash_lane (seed, 2), 1.8f) * proportion[one];
    return { .kind = odds[i].kind,
             .length = odds[i].least + (odds[i].most - odds[i].least) *
                                         size.numerical_value_in (one),
             .seed = seed };
  }

  seconds_t bite_wait (std::uint32_t seed) {
    return (4.0f + 12.0f * hash_lane (seed, 3)) * u::s;
  }

  seconds_t play_seconds (const Fish& fish) {
    // A bigger fish fights longer: four seconds more a metre.
    const meters_t len =
      std::isfinite (meters_value (fish.length)) && fish.length > 0.0f * u::m
        ? fish.length
        : 0.0f * u::m;
    return 2.2f * u::s + 4.0f * u::s / u::m * len;
  }

  void cast_line (Line& line,
                  const position_t& stand,
                  const position_t& aim,
                  Waters waters,
                  bool upland,
                  play_time_t now) {
    using namespace fishing_parts;
    ++line.casts;
    line.phase = Line::Phase::casting;
    line.since = now;
    line.stand = stand;
    line.aim = aim;
    line.bobber = aim;
    line.waters = waters;
    line.upland = upland;
    line.fish = fish_for (waters, upland, chance (line));
    line.bite_at = now + duration_t (cast_seconds + bite_wait (chance (line)));
    line.next_splash = now + duration_t (cast_seconds);
  }

  bool tend_line (Fishing& fishing, play_time_t now, bool strike) {
    using namespace fishing_parts;
    Line& line = fishing.line;
    Creel& creel = fishing.creel;
    const seconds_t age = seconds_between (now, line.since);
    if (!std::isfinite (seconds_value (age)))
      return false;
    const auto begin = [&] (Line::Phase phase) {
      line.phase = phase;
      line.since = now;
    };
    switch (line.phase) {
    case Line::Phase::idle:
      return false;
    case Line::Phase::casting:
      if (age >= cast_seconds)
        begin (Line::Phase::waiting);
      return strike;
    case Line::Phase::waiting:
      if (strike) {
        begin (Line::Phase::empty);
        return true;
      }
      if (now >= line.bite_at)
        begin (Line::Phase::biting);
      return false;
    case Line::Phase::biting:
      if (strike) {
        begin (Line::Phase::playing);
        return true;
      }
      if (age > strike_seconds) {
        // It got away with the bait; another may come.
        creel.last = line.fish;
        creel.last_lost = true;
        creel.last_time = now;
        ++line.casts;
        line.fish = fish_for (line.waters, line.upland, chance (line));
        line.bite_at = now + duration_t (bite_wait (chance (line)));
        begin (Line::Phase::waiting);
      }
      return false;
    case Line::Phase::playing:
      if (age > play_seconds (line.fish)) {
        line.bobber = fish_in_water (line, now);
        creel.fish.push_back (line.fish);
        creel.last = line.fish;
        creel.last_lost = false;
        creel.last_time = now;
        begin (Line::Phase::landed);
      }
      return strike;
    case Line::Phase::landed:
      if (age > landed_seconds)
        begin (Line::Phase::idle);
      return strike;
    case Line::Phase::empty:
      if (age > wind_seconds)
        begin (Line::Phase::idle);
      return strike;
    }
    return false;
  }

  position_t fish_in_water (const Line& line, play_time_t now) {
    using namespace fishing_parts;
    if (line.phase != Line::Phase::playing)
      return line.bobber;
    const seconds_t t = seconds_between (now, line.since);
    const proportion_t done =
      clamp_share ((t / play_seconds (line.fish)).numerical_value_in (one));
    const proportion_t eased =
      band (0.0f * proportion[one], 1.0f * proportion[one], done);
    // It runs from side to side as it is wound in to a few metres out.
    const displacement_t in = flat (line.stand - line.bobber);
    const direction_t side = unit_or (cross (in, world_up), east);
    return line.bobber + shift (in * (0.6f * eased.numerical_value_in (one))) +
           shift (along (side,
                         (1.0f - done.numerical_value_in (one)) * 1.1f *
                           std::sin (2.3f * seconds_value (t)) * u::m)) -
           shift (along (world_up, 0.05f * u::m));
  }

  std::optional<RodPose>
  rod_pose (const Line& line, play_time_t now, seconds_t clock) {
    using namespace fishing_parts;
    const seconds_t age = seconds_between (now, line.since);
    if (!std::isfinite (seconds_value (age)) ||
        !std::isfinite (seconds_value (clock)))
      return std::nullopt;
    RodPose rod;
    rod.water = line.bobber;
    switch (line.phase) {
    case Line::Phase::idle:
      return std::nullopt;
    case Line::Phase::casting: {
      // Take up the rod at the thigh, load the back cast, then accelerate
      // through the release. The cork is in the hand before the rod goes
      // overhead. The line still lands on the simulation's cast tick.
      constexpr auto angle = inclination[u::rad];
      constexpr auto release = .52f * u::s;
      const auto rest =
        (.55f + .03f * libm::sin (clock * (.7f * u::rad / u::s))) * angle;
      // The wrist already eases into the grip. Give that part a
      // uniform lift to avoid accelerating it twice.
      rod.raise =
        age < .20f * u::s
          ? mix (0.f * angle,
                 .29f * angle,
                 clamp_share (scalar_value (age / (.20f * u::s))))
        : age < .425f * u::s ? mix (.29f * angle,
                                    1.92f * angle,
                                    band (.20f * u::s, .425f * u::s, age))
        : age < .66f * u::s
          ? mix (1.92f * angle,
                 .295f * angle,
                 band (.425f * u::s, .66f * u::s, age))
          : mix (.295f * angle, rest, band (.66f * u::s, cast_seconds, age));
      const proportion_t flown = band (release, cast_seconds, age);
      rod.water = line.aim;
      rod.out = flown;
      rod.arc = 2.6f * flown.numerical_value_in (one) *
                (1.0f - flown.numerical_value_in (one)) * u::m;
      rod.tight = 0.6f * (1.0f * proportion[one] - flown);
      break;
    }
    case Line::Phase::waiting: {
      rod.raise = (0.55f + 0.03f * std::sin (0.7f * seconds_value (clock))) *
                  inclination[u::rad];
      // Before the take, a few nibbles.
      const seconds_t coming = seconds_between (line.bite_at, now);
      const meters_t nibble =
        coming < 2.2f * u::s && coming > 0.0f * u::s
          ? 0.035f * std::max (0.0f, std::sin (11.0f * seconds_value (clock))) *
              std::max (0.0f, std::sin (2.9f * seconds_value (clock))) * u::m
          : 0.0f * u::m;
      rod.water =
        rod.water +
        shift (along (world_up,
                      0.012f * std::sin (2.1f * seconds_value (clock)) * u::m -
                        nibble));
      break;
    }
    case Line::Phase::biting: {
      // Pulled under, jerking.
      const auto dip = band (seconds_t {}, .14f * u::s, age);
      rod.raise =
        mix ((.55f + .03f * libm::sin (clock * (.7f * u::rad / u::s))) *
               inclination[u::rad],
             .48f * inclination[u::rad],
             dip);
      rod.water =
        rod.water -
        shift (along (world_up,
                      (.12f + .04f * std::sin (17.f * seconds_value (clock))) *
                        u::m * dip.numerical_value_in (one)));
      rod.bend = (.25f + .1f * std::sin (13.f * seconds_value (clock))) * dip;
      rod.tight = .8f * dip;
      break;
    }
    case Line::Phase::playing: {
      // Take up the slack with a quick lift, then play the fish. Ease
      // into the same elevation the landing sequence starts from.
      const auto strike = band (seconds_t {}, .26f * u::s, age);
      const auto left = play_seconds (line.fish) - age;
      const auto fight = band (seconds_t {}, .31f * u::s, left);
      rod.raise =
        mix (.48f * inclination[u::rad],
             mix (.95f * inclination[u::rad],
                  (.95f + .12f * libm::sin (clock * (4.7f * u::rad / u::s))) *
                    inclination[u::rad],
                  fight),
             strike);
      rod.bend =
        mix (.25f * proportion[one],
             mix (.5f * proportion[one],
                  (.6f + .18f * std::sin (7.3f * seconds_value (clock))) *
                    proportion[one],
                  fight),
             strike);
      rod.tight = 1.0f * proportion[one];
      rod.water = fish_in_water (line, now);
      rod.fish_on = true;
      rod.fish = line.fish;
      rod.wriggle = std::sin (9.0f * seconds_value (clock)) * wriggle[one];
      break;
    }
    case Line::Phase::landed: {
      // Lifted out, swung in, and the rod lowered to bring it to eye
      // level.
      const proportion_t lifted = band (0.0f * u::s, 0.6f * u::s, age);
      const proportion_t lowered = band (0.7f * u::s, 1.4f * u::s, age);
      rod.raise = mix (
        mix (0.95f * inclination[u::rad], 1.2f * inclination[u::rad], lifted),
        0.4f * inclination[u::rad],
        lowered);
      rod.bend = mix (0.5f * proportion[one], 0.15f * proportion[one], lifted);
      rod.out = 1.0f * proportion[one] - lifted;
      rod.arc = 0.8f * libm::sin (pi * lifted.numerical_value_in (one)) * u::m;
      rod.tight = 1.0f * proportion[one];
      rod.fish_on = true;
      rod.fish = line.fish;
      rod.wriggle = std::sin (11.0f * seconds_value (clock)) *
                    mix (1.0f * wriggle[one], 0.4f * wriggle[one], lifted);
      break;
    }
    case Line::Phase::empty: {
      const proportion_t wound = band (0.0f * u::s, wind_seconds, age);
      rod.raise =
        mix (0.55f * inclination[u::rad], 1.1f * inclination[u::rad], wound);
      rod.out = 1.0f * proportion[one] - wound;
      rod.arc = 0.6f * libm::sin (pi * wound.numerical_value_in (one)) * u::m;
      rod.tight = 0.7f * proportion[one];
      break;
    }
    }
    return rod;
  }

  position_t rod_hand (const AvatarSkeleton& k, radians_t raise) {
    using namespace fishing_parts;
    const direction_t chest_right =
      unit_or (cross (k.chest_up, k.chest_forward), k.right);
    // Out before the belly; swung back, up by the shoulder.
    const proportion_t back = band (.96f * u::rad, 1.92f * u::rad, raise);
    return k.shoulder[1] +
           shift (
             along (k.chest_forward, mix (0.36f * u::m, 0.12f * u::m, back))) +
           shift (along (k.chest_up, mix (-0.24f * u::m, 0.12f * u::m, back))) +
           shift (along (chest_right, 0.04f * u::m));
  }

  namespace fishing_parts {
    struct RodAxes {
      direction_t ahead, right, rod_way, under;
    };

    // From the wrist rather than the palm, which has yet to close
    // around the shaft. At the tiller the line goes over the side.
    RodAxes rod_axes (const AvatarSkeleton& k, const RodPose& rod) {
      const direction_t ahead = unit_or (flat (rod.water - k.wrist[1]),
                                         unit_or (flat (k.forward), north));
      const direction_t right = unit_or (cross (world_up, ahead), east);
      const direction_t rod_way =
        unit_of (ahead * libm::cos (rod.raise) +
                 world_up * libm::sin (rod.raise) + right * 0.10f);
      return { ahead, right, rod_way, unit_of (cross (right, rod_way)) };
    }

    struct Tackle {
      RodAxes axes;
      position_t hand, straight_tip, end;
    };

    Tackle tackle (const AvatarSkeleton& k, const RodPose& rod) {
      const auto axes = rod_axes (k, rod);
      const position_t hand = hand_grip (k, 1);
      const position_t straight_tip =
        hand + shift (along (axes.rod_way, rod_length - rod_butt));
      const position_t hang =
        straight_tip - shift (along (world_up, 0.45f * u::m));
      const position_t water_end =
        rod.water + shift (along (world_up, rod.arc));
      const position_t end = mix (hang, water_end, rod.out);
      return { axes, hand, straight_tip, end };
    }

    constexpr meters_t mount = .074f * u::m;

    struct Crank {
      position_t axle, pivot, pin, knob;
    };

    Crank crank (const Tackle& line, const RodPose& rod, seconds_t time) {
      const auto& [ahead, right, rod_way, under] = line.axes;
      const auto axle = line.hand + shift (along (rod_way, mount)) +
                        shift (along (under, .062f * u::m));
      const auto pivot = axle - shift (along (right, .056f * u::m));
      // Rest the hand at the bottom of the stroke until the line
      // tightens. Engage with the rod lift, so the first frame of a
      // strike cannot jump the hand half a turn around the spool.
      const auto turn = time * (8.5f * u::rad / u::s);
      const auto wind = band (
        .48f * inclination[u::rad], .82f * inclination[u::rad], rod.raise);
      const auto active =
        rod.fish_on ? rod.out * wind.numerical_value_in (one) : proportion_t {};
      const auto forward =
        ahead * libm::cos (rod.raise) + world_up * libm::sin (rod.raise);
      const auto swing = mix (
        under, forward * libm::sin (turn) + under * libm::cos (turn), active);
      // The hinged lever unfolds as the spool takes up the slack.
      // Keep its full length even halfway between opposite directions.
      const auto w = active.numerical_value_in (one);
      const auto folded = std::sqrt (
        std::max (0.f, 2.f * w * (1.f - w) * (1.f - libm::cos (turn))));
      const auto pin =
        pivot + shift (along (swing - right * folded, .043f * u::m));
      return { axle, pivot, pin, pin - shift (along (right, .041f * u::m)) };
    }
  }

  RodGrips
  rod_grips (const AvatarSkeleton& k, const RodPose& rod, bool at_helm) {
    using namespace fishing_parts;
    const auto [ahead, right, rod_way, under] = rod_axes (k, rod);
    const auto side = unit_of (cross (rod_way, under));
    // Roll the cork in the palm as the elbow opens. Keep the thumb
    // along the shaft even as the arm passes the vertical on a cast.
    const auto arm = unit_or (k.wrist[1] - k.elbow[1], k.forward);
    const auto along_arm = direction_value (arm);
    const auto roll =
      std::clamp (.73f - .80f * dot (along_arm, direction_value (side)) -
                    .52f * dot (along_arm, direction_value (under)),
                  .38f,
                  1.42f) *
      u::rad;
    // At the helm only one hand holds the rod. It can turn freely on
    // the cork as the line crosses from one gunwale to the other.
    const auto fingers = at_helm
                           ? unit_or (square_off (arm, rod_way), under)
                           : under * libm::cos (roll) - side * libm::sin (roll);
    const auto pitch = mix (.06f * u::rad,
                            .74f * u::rad,
                            band (.55f * inclination[u::rad],
                                  1.10f * inclination[u::rad],
                                  rod.raise));
    const auto crank = ahead * libm::cos (pitch) + world_up * libm::sin (pitch);
    return { { fingers, unit_of (cross (rod_way, fingers)) },
             { crank, unit_of (cross (crank, right)) } };
  }

  position_t
  reel_handle (const AvatarSkeleton& k, const RodPose& rod, seconds_t time) {
    using namespace fishing_parts;
    return crank (tackle (k, rod), rod, time).knob;
  }

  position_t line_end (const AvatarSkeleton& k, const RodPose& rod) {
    return fishing_parts::tackle (k, rod).end;
  }

  void draw_rod (render::DrawList& dl,
                 const AvatarSkeleton& k,
                 const RodPose& rod,
                 seconds_t time) {
    using namespace fishing_parts;
    const auto line_pose = tackle (k, rod);
    const auto& [axes, hand, straight_tip, end] = line_pose;
    const auto& [ahead, right, rod_way, under] = axes;
    // The rod bends toward what pulls it, and droops a little anyway.
    const displacement_t pull =
      square_off<displacement_t> (end - straight_tip, rod_way);
    const direction_t toward = unit_or (pull, -world_up);
    const proportion_t bend = 0.04f * proportion[one] + 0.30f * rod.bend;
    const meters_t bent = quantity_cast<isq::length> (bend * rod_length);
    constexpr int pieces = 8;
    // Only the blank flexes. Keep the first joint inside its ferrule.
    constexpr meters_t socket = .080f * u::m;
    const auto root = hand + shift (along (rod_way, socket));
    position_t points[pieces + 1];
    for (int i = 0; i <= pieces; ++i) {
      const proportion_t s = static_cast<float> (i) / pieces * proportion[one];
      const auto sv = s.numerical_value_in (one);
      points[i] =
        mix (root, straight_tip, s) + shift (along (toward, bent * sv * sv));
    }
    const position_t tip = points[pieces];

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);
    // The oak crank spindle is long enough to reach the little finger.
    // The cork and handle share the hand's 32 mm contact diameter.
    constexpr DisplayColor iron (.135f, .163f, .18f);
    constexpr DisplayColor copper (.78f, .52f, .24f);
    constexpr DisplayColor cork (.69f, .52f, .32f);
    constexpr DisplayColor grain (.52f, .33f, .19f);
    constexpr DisplayColor steel (.61f, .67f, .70f);
    constexpr DisplayColor braid (.24f, .47f, .42f);
    constexpr DisplayColor wood (.45f, .25f, .13f);
    constexpr Course handle[] = { { -rod_butt, {}, iron },
                                  { -rod_butt, .012f * u::m, iron },
                                  { -.312f * u::m, .018f * u::m, iron },
                                  { -.300f * u::m, .018f * u::m, copper },
                                  { -.295f * u::m, .017f * u::m, grain },
                                  { -.271f * u::m, .017f * u::m, cork },
                                  { -.108f * u::m, .014f * u::m, grain },
                                  { -.102f * u::m, .015f * u::m, cork },
                                  { -.082f * u::m, .016f * u::m, iron },
                                  { -.067f * u::m, .016f * u::m, copper },
                                  { -.063f * u::m, .016f * u::m, cork },
                                  { .057f * u::m, .016f * u::m, iron },
                                  { .065f * u::m, .018f * u::m, copper },
                                  { .069f * u::m, .018f * u::m, iron },
                                  { .082f * u::m, .017f * u::m, iron },
                                  { .088f * u::m, .010f * u::m, iron },
                                  { .088f * u::m, {}, iron } };
    lathe<10> (dl, hand, rod_way, right, handle);
    dl.color (0.20f, 0.13f, 0.08f);
    for (int i = 0; i < pieces; ++i) {
      const proportion_t s = static_cast<float> (i) / pieces * proportion[one];
      strand (dl, points + i, 2, mix (0.010f * u::m, 0.004f * u::m, s), 5);
    }
    const auto [axle, pivot, pin, knob] = crank (line_pose, rod, time);
    const position_t bracket[] = {
      hand + shift (along (rod_way, mount)), axle, pivot, pin
    };
    dl.color (steel);
    strand (dl, bracket, 4, .007f * u::m, 7);
    constexpr Course spool[] = { { -.031f * u::m, {}, copper },
                                 { -.030f * u::m, .014f * u::m, iron },
                                 { -.027f * u::m, .031f * u::m, copper },
                                 { -.023f * u::m, .033f * u::m, iron },
                                 { -.019f * u::m, .025f * u::m, braid },
                                 { .019f * u::m, .025f * u::m, iron },
                                 { .023f * u::m, .033f * u::m, copper },
                                 { .027f * u::m, .031f * u::m, iron },
                                 { .029f * u::m, .016f * u::m, copper },
                                 { .031f * u::m, .010f * u::m, copper },
                                 { .031f * u::m, {}, copper } };
    lathe<14> (dl, axle, right, rod_way, spool);
    constexpr Course spindle[] = { { -.046f * u::m, {}, copper },
                                   { -.044f * u::m, .012f * u::m, wood },
                                   { -.038f * u::m, .017f * u::m, wood },
                                   { -.010f * u::m, .016f * u::m, wood },
                                   { .031f * u::m, .016f * u::m, copper },
                                   { .037f * u::m, .014f * u::m, iron },
                                   { .044f * u::m, {}, iron } };
    lathe<10> (dl, knob, right, rod_way, spindle);

    // The line, sagging as much as it is slack.
    constexpr int stretch = 14;
    position_t line[stretch + 1];
    const meters_t span = length_of (end - tip);
    const meters_t sag =
      (0.08f * (1.0f - rod.tight.numerical_value_in (one)) + 0.005f) * span;
    for (int i = 0; i <= stretch; ++i) {
      const proportion_t s = static_cast<float> (i) / stretch * proportion[one];
      const auto sv = s.numerical_value_in (one);
      line[i] = mix (tip, end, s) -
                shift (along (world_up, sag * 4.0f * sv * (1.0f - sv)));
    }
    dl.color (0.86f, 0.88f, 0.84f);
    strand (dl, line, stretch + 1, 0.003f * u::m, 4);

    if (rod.fish_on) {
      // Out of the water it hangs from its mouth; in it, it heads away.
      const direction_t away = unit_or (flat (end - k.pelvis), ahead);
      const direction_t along_fish =
        unit_or (mix<direction_t> (-world_up, away, rod.out), away);
      // Use the bearing from the bank. The hanging body is exactly
      // vertical, where a cross with its spine would flip the fish.
      const direction_t side = unit_or (cross (world_up, away), right);
      const direction_t back =
        unit_or (mix<direction_t> (side, world_up, rod.out), world_up);
      draw_fish (dl,
                 rod.fish,
                 end,
                 along_fish,
                 back,
                 1.0f * scale_factor[one],
                 rod.wriggle);
    } else {
      draw_float (dl, end, right, time, rod.tight);
    }
    dl.end ();
    dl.state (render::DrawState ());
  }

  void draw_fishing_rings (render::DrawList& dl,
                           const RodPose& rod,
                           meters_t level,
                           seconds_t time) {
    using namespace fishing_parts;
    // The local and remote rods already agree on the end of the line.
    // A completely wound-in float, a cast in the air or a landed fish
    // can't stir the water.
    if (rod.out < .98f * proportion[one] || rod.arc > .01f * u::m ||
        abs (y_of (rod.water) - level) > .25f * u::m)
      return;
    const auto centre = at_height (plan (rod.water), level + .008f * u::m);
    const auto pull = rod.fish_on ? 1.f : rod.tight.numerical_value_in (one);
    const auto clock = seconds_value (time);
    render::DrawState state;
    state.blend = true;
    state.cull = state.depth_write = false;
    dl.state (state);
    dl.lit (true);
    dl.fogged (true);
    dl.normal (world_up);
    dl.begin (render::Prim::Quads);
    // Opposite faces of a capillary wave. Break up both highlights
    // along the circumference, letting the underlying reflection through.
    constexpr int steps = 42;
    for (int ring = 0; ring < 3; ++ring) {
      const auto beat = clock * .56f + ring / 3.f;
      const auto age = beat - std::floor (beat);
      const auto fade = std::min (1.f, age * 10.f) * (1.f - age);
      const auto crest = (.063f + age * (.485f + .3f * pull)) * u::m;
      const auto width = (.006f + .008f * age + .006f * pull) * u::m;
      struct Point {
        position_t inside, rim, outside;
        opacity_t glint;
      };
      const auto edge = [&] (int j) {
        const auto angle = tau * j / steps;
        const auto wave = 6.f * angle + (1.3f * clock + ring) * u::rad;
        const auto along_wave =
          unit_direction (Vec3 (libm::cos (angle), 0.f, libm::sin (angle)));
        const auto r = crest * (1.f + .023f * libm::sin (wave));
        const auto hit = .65f + .35f * libm::cos (wave - 4.f * angle);
        return Point { centre + shift (along (along_wave, r - width)),
                       centre + shift (along (along_wave, r)),
                       centre + shift (along (along_wave, r + width)),
                       (.4f + .27f * pull) * hit * hit * fade * opacity[one] };
      };
      const auto put = [&] (position_t p, DisplayColor tint, opacity_t a) {
        dl.color (tint, opacity_value (a));
        dl.vertex (p);
      };
      auto a = edge (0);
      for (int j = 1; j <= steps; ++j) {
        const auto b = edge (j);
        constexpr DisplayColor shade (.07f, .14f, .19f);
        constexpr DisplayColor light (.86f, .958f, 1.f);
        put (a.inside, shade, {});
        put (b.inside, shade, {});
        put (b.rim, shade, b.glint);
        put (a.rim, shade, a.glint);
        put (a.rim, light, a.glint);
        put (b.rim, light, b.glint);
        put (b.outside, light, {});
        put (a.outside, light, {});
        a = b;
      }
    }
    dl.end ();
    dl.state (render::DrawState ());
  }

  void draw_fish (render::DrawList& dl,
                  const Fish& fish,
                  const position_t& mouth,
                  const direction_t& along_way,
                  const direction_t& back_way,
                  scale_factor_t scale_q,
                  wriggle_t wriggle_q,
                  quantity<doneness[one], float> cooked) {
    using namespace fishing_parts;
    const Look look = look_of (fish.kind);
    const scale_factor_t size_scale =
      quantity_cast<scale_factor> (fish_drawn * scale_q);
    if (!(fish.length > 0.0f * u::m) ||
        !std::isfinite (meters_value (fish.length)) ||
        !(size_scale > 0.0f * scale_factor[one]) ||
        !std::isfinite (size_scale.numerical_value_in (one)) ||
        !std::isfinite (wriggle_q.numerical_value_in (one)))
      return;
    const direction_t ahead = unit_or (along_way, north);
    const direction_t back_fallback =
      std::fabs (direction_value (ahead)[1]) < 0.9f ? world_up : east;
    const direction_t back =
      unit_or (square_off (back_way, ahead),
               unit_of (square_off (back_fallback, ahead)));
    const direction_t side = unit_of (cross (ahead, back));
    // Build in the fish's frame. At a bank 40 km from the origin a
    // world-space pupil or fin ray can be smaller than a float's ulp.
    dl.push ();
    dl.mult (Mat4::basis (direction_value (ahead),
                          direction_value (back),
                          direction_value (side),
                          position_value (mouth)));
    const meters_t fork_length =
      fish.length * size_scale.numerical_value_in (one);
    const meters_t body = fork_length * 0.835f;
    const meters_t depth =
      0.5f * fork_length * look.depth.numerical_value_in (one);
    const bool pike = fish.kind == FishKind::pike;
    const bool cod = fish.kind == FishKind::cod;
    const bool silver =
      fish.kind == FishKind::herring || fish.kind == FishKind::roach;
    const meters_t width = depth * (pike || cod ? 0.61f
                                    : silver    ? 0.38f
                                                : 0.47f);
    const auto flex = 0.09f * body * wriggle_q.numerical_value_in (one);
    const auto point = [&] (auto x, auto y, auto z) {
      return displacement (x * body, y * depth, z * width + x * x * flex);
    };
    const auto dye = [] (DisplayColor a, DisplayColor b, auto weight) {
      return mix_display (
        a, b, std::clamp (weight, 0.f, 1.f) * blend_weight[one]);
    };
    const auto paint = [&] (DisplayColor c) { dl.color (cook (c, cooked)); };
    const DisplayColor dark (0.055f, 0.072f, 0.068f);
    const DisplayColor pearl (1.f, .96f, .82f);
    const auto flank = look.bars ? DisplayColor (.65f, .69f, .25f)
                       : pike    ? DisplayColor (.45f, .52f, .22f)
                       : fish.kind == FishKind::arctic_char
                         ? DisplayColor (.35f, .48f, .51f)
                         : dye (look.back, look.belly, silver ? .67f : .45f);
    const auto sheen = dye (flank, pearl, .35f);
    // Stations from lips to caudal peduncle. The lower jaw leads on a
    // pike, while a perch's forehead rises sharply into a high back.
    constexpr int rings = 20;
    constexpr int sides = 16;
    constexpr std::array outline { .10f, .43f, .60f, .72f, .81f, .88f, .94f,
                                   .98f, 1.f,  1.f,  .98f, .94f, .88f, .80f,
                                   .72f, .62f, .51f, .41f, .32f, .27f, .28f };
    constexpr std::array long_jaw { .13f, .24f, .29f, .38f, .57f, .74f, .83f,
                                    .92f, .98f, 1.f,  1.f,  .98f, .96f, .93f,
                                    .89f, .84f, .75f, .61f, .47f, .39f, .41f };
    const auto& profile = pike ? long_jaw : outline;
    const auto size = [&] (auto x) {
      const auto station = std::clamp (x * rings, 0.f, 1.f * rings);
      const int i = std::min (int (station), rings - 1);
      return std::lerp (profile[i], profile[i + 1], station - i);
    };
    const auto rise = [&] (auto x) {
      return (look.bars ? .19f : .085f) * std::sin (x * 4.7f) -
             (pike ? .19f : .08f) * std::max (0.f, 1.f - 4.f * x);
    };
    const auto beam = [&] (auto x) {
      return size (x) * (1.09f - .37f * x) *
             (x > .7f ? 1.f - .9f * (x - .7f) : 1.f);
    };
    const auto surface = [&] (auto x, auto y, int hand, auto lift) {
      const auto h = (y - rise (x)) / size (x);
      return point (
        x,
        y,
        hand * (beam (x) * std::sqrt (std::max (0.f, 1.f - h * h)) + lift));
    };
    struct Skin {
      displacement_t at {};
      direction_t normal {};
      DisplayColor color;
    };
    const auto emit = [&] (const Skin& v) {
      dl.normal (v.normal);
      dl.color (v.color);
      dl.vertex (v.at);
    };
    const auto raw = cooked < 1.f * doneness[one];
    dl.material (.08f, raw ? .31f : .44f, raw ? .34f : .12f);
    std::array<Skin, sides> last {}, row {};
    for (int i = 0; i <= rings; ++i) {
      const auto x = 1.f * i / rings;
      for (int j = 0; j < sides; ++j) {
        const auto angle = tau * j / sides;
        const auto y = libm::sin (angle), z = libm::cos (angle);
        const auto rim = [&] (auto station) {
          return point (
            station, rise (station) + y * size (station), z * beam (station));
        };
        const auto around = displacement (
          meters_t {}, depth * size (x) * z, -width * beam (x) * y);
        const auto tangent = rim (x + .03f) - rim (x - .03f);
        const auto n = unit_or (cross (tangent, around), north);
        auto c = dye (look.belly, flank, (y + .62f) * 2.f);
        c = dye (c, look.back, (y - .08f) * 1.38f);
        c = dye (c, dark, .47f * std::max (0.f, y * 4.f - 3.f));
        if (j == 0 || j == sides / 2)
          c = dye (c, sheen, .64f);
        if (j == 1 || j == sides / 2 - 1)
          c = dye (c, pearl, silver ? .43f : .14f);
        if (i < 5)
          c = dye (c, look.back, .19f);
        if (look.bars && i >= 5 && i <= 18 && (i - 5) % 3 == 0)
          c = dye (c, dark, .9f * std::clamp ((y + .48f) * 2.4f, 0.f, 1.f));
        if (cooked > .25f * doneness[one] && (i == 6 || i == 9 || i == 12) &&
            std::abs (y) < .8f)
          c = dye (c, pearl, .7f * (cooked.numerical_value_in (one) - .25f));
        row[j] = { rim (x), n, cook (c, cooked) };
      }
      if (i > 0) {
        for (int j = 0; j < sides; ++j) {
          const int k = (j + 1) % sides;
          emit (last[j]);
          emit (row[j]);
          emit (row[k]);
          emit (last[j]);
          emit (row[k]);
          emit (last[k]);
        }
      }
      if (i == 0 || i == rings) {
        paint (i == 0 ? dark : look.fin);
        dl.normal (i == 0 ? -east : east);
        for (int j = 0; j < sides; ++j) {
          dl.vertex (point (x, rise (x), 0.f));
          dl.vertex (row[j].at);
          dl.vertex (row[(j + 1) % sides].at);
        }
      }
      last.swap (row);
    }

    // A fin is a fan of rays with a scalloped web. Colour the ribs
    // separately so their stripes survive even on the end of the line.
    const auto fan =
      [&] (auto root, auto edge, int rays, DisplayColor c, int hand = 1) {
        const auto ray = [&] (int i, bool tip) {
          const auto v = .5f * i / rays;
          const auto shade = i % 2 ? .77f : 1.12f;
          const auto color =
            tip ? dye (c, pearl, .14f) : dye (c, look.back, .44f);
          paint (scale_display (color, shade * scale_factor[one]));
          dl.normal (unit_direction (normalized (Vec3 (.08f, .13f, hand))));
          const auto a = root (v);
          dl.vertex (tip ? a + (edge (v) - a) * (i % 2 ? .96f : 1.f) : a);
        };
        for (int i = 0; i < 2 * rays; ++i) {
          ray (i, false);
          ray (i, true);
          ray (i + 1, true);
          ray (i, false);
          ray (i + 1, true);
          ray (i + 1, false);
        }
      };
    dl.material (.025f, .47f, .09f);
    const auto tail = [&] (auto v) {
      const auto h = 2.f * v - 1.f, a = std::abs (h);
      const auto fork = cod ? -.04f : silver ? .115f : .068f;
      return point (1.196f + a * a * fork - .022f * a,
                    h * (pike ? 1.66f : 1.03f),
                    .04f * h);
    };
    fan (
      [&] (auto v) {
        return point (.975f, .48f * (v - .5f) + rise (1.f), 0.f);
      },
      tail,
      12,
      look.fin);
    const auto dorsal =
      [&] (auto start, auto end, auto height, int rays, DisplayColor web) {
        const auto root = [&] (auto v) {
          const auto x = std::lerp (start, end, v);
          return point (
            x, rise (x) + std::copysign (size (x) * .84f, height), 0.f);
        };
        fan (
          root,
          [&] (auto v) {
            const auto x = std::lerp (start, end, v);
            const auto tall = std::pow (1.f - v, look.sail ? .28f : .72f);
            return point (x + .065f + .035f * v,
                          rise (x) + std::copysign (size (x), height) +
                            height * tall,
                          .035f * v);
          },
          rays,
          web);
      };
    if (cod) {
      dorsal (.27f, .41f, .59f, 6, look.fin);
      dorsal (.47f, .65f, .42f, 7, look.fin);
      dorsal (.71f, .89f, .40f, 6, look.fin);
      dorsal (.49f, .65f, -.41f, 6, look.fin);
    } else if (pike) {
      dorsal (.72f, .91f, .92f, 8, look.fin);
    } else if (look.bars) {
      dorsal (.29f, .55f, .71f, 9, look.back);
      dorsal (.59f, .76f, .41f, 6, look.fin);
    } else {
      dorsal (look.sail ? .27f : .43f,
              look.sail ? .71f : .62f,
              look.sail ? 1.05f : .55f,
              9,
              look.fin);
      if (!silver)
        dorsal (.80f, .84f, .22f, 3, look.fin);
    }
    dorsal (.71f, .86f, pike ? -.82f : -.44f, 7, look.fin);
    // Scale flecks, the gill cover and eyes follow the skin, including
    // the bend of a hooked fish. Both sides are visible in a swing.
    const auto radius = (depth / body).numerical_value_in (one);
    const auto gill = pike ? .29f : .226f;
    const auto eye = pike ? .179f : .123f;
    for (const int hand : { -1, 1 }) {
      dl.normal (north * hand);
      const auto disc =
        [&] (auto x, auto y, auto r, auto lift, DisplayColor c, int sides) {
          paint (c);
          const auto edge = [&] (int i) {
            const auto a = tau * i / sides;
            return surface (x + radius * r * libm::cos (a),
                            y + r * libm::sin (a),
                            hand,
                            lift);
          };
          const auto centre = surface (x, y, hand, lift + .025f);
          for (int i = 0; i < sides; ++i) {
            dl.vertex (centre);
            dl.vertex (edge (i));
            dl.vertex (edge (i + 1));
          }
        };
      if (look.spots || look.pale_spots) {
        for (int i = 0; i < (pike ? 39 : 28); ++i) {
          const auto seed = fish.seed + i * 19u;
          const auto x = gill + .04f + .56f * hash_lane (seed, 4);
          const auto y =
            rise (x) + size (x) * (hash_lane (seed, 5) * 1.15f - .43f);
          const auto r = .042f + .049f * hash_lane (seed, 6);
          const bool red = fish.kind == FishKind::brown_trout && i % 4 == 1;
          if (red)
            disc (x, y, r * 1.52f, .034f, pearl, 7);
          disc (x,
                y,
                r,
                .047f,
                red               ? DisplayColor (.92f, .19f, .065f)
                : look.pale_spots ? pearl
                                  : dark,
                6);
        }
      }
      const auto stripe = [&] (auto curve, DisplayColor c, int steps) {
        paint (c);
        for (int i = 0; i < steps; ++i) {
          const auto a = 1.f * i / steps, b = 1.f * (i + 1) / steps;
          dl.vertex (curve (a, 0));
          dl.vertex (curve (b, 0));
          dl.vertex (curve (b, 1));
          dl.vertex (curve (a, 0));
          dl.vertex (curve (b, 1));
          dl.vertex (curve (a, 1));
        }
      };
      // A silver lateral line down each flank, bending over the fin.
      stripe (
        [&] (auto v, int rim) {
          const auto x = gill + (.978f - gill) * v;
          return surface (x,
                          rise (x) +
                            (.17f - .16f * v + (cod ? .061f : .026f) * rim) *
                              size (x),
                          hand,
                          .015f);
        },
        dye (flank, pearl, cod ? .95f : .64f),
        18);
      for (int i = 0; i < 2; ++i)
        stripe (
          [&] (auto v, int rim) {
            const auto y = .64f - 1.19f * v;
            return surface (gill - .026f * y - .132f * y * y -
                              .012f * (i + rim),
                            y,
                            hand,
                            .044f);
          },
          i ? sheen : dye (look.back, dark, .72f),
          10);
      stripe (
        [&] (auto v, int rim) {
          const auto x = .002f + v * (pike ? .173f : .108f);
          return surface (x,
                          rise (x) - (.086f + .042f * rim) * size (x) - .1f * v,
                          hand,
                          .026f);
        },
        dark,
        7);
      const auto iris = fish.kind == FishKind::roach
                          ? DisplayColor (1.f, .31f, .08f)
                          : DisplayColor (.99f, .77f, .26f);
      disc (eye, .228f, .197f, .060f, dark, 14);
      disc (eye, .228f, .155f, .078f, iris, 14);
      disc (eye - .003f, .228f, .103f, .098f, dark, 12);
      disc (eye - .04f * radius, .271f, .037f, .132f, pearl, 7);
      // A swept pectoral and a shorter lower fin.
      fan (
        [&] (auto v) {
          return surface (gill + .01f * v, -.13f - .21f * v, hand, .026f);
        },
        [&] (auto v) {
          return point (gill + .128f + .035f * std::sin (v * 3.14f),
                        -.29f - .36f * v,
                        hand * 1.33f);
        },
        6,
        look.fin,
        hand);
      fan (
        [&] (auto v) {
          return point (.40f + .065f * v, rise (.4f) - .78f, hand * .44f);
        },
        [&] (auto v) {
          return point (
            .51f + .068f * v, rise (.4f) - 1.34f + .14f * v, hand * .69f);
        },
        4,
        look.fin,
        hand);
    }
    if (cod) {
      const auto chin = point (.092f, -.48f, 0.f);
      paint (look.belly);
      dl.normal (north);
      dl.vertex (chin);
      dl.vertex (point (.105f, -.46f, 0.f));
      dl.vertex (point (.118f, -.94f, 0.f));
    }
    dl.plain ();
    dl.pop ();
  }
}
