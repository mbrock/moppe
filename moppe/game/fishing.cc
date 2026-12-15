#include <moppe/game/fishing.hh>

#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>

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

    // A small ball of `radius` at `centre`, its upper half in `top` and
    // its lower in `bottom`: the float.
    void ball (render::DrawList& dl,
               const position_t& centre,
               meters_t radius,
               DisplayColor top,
               DisplayColor bottom) {
      constexpr int rings = 6;
      constexpr int sides = 8;
      const auto at = [&] (int ring, int side) {
        const radians_t polar = pi * ring / rings;
        const radians_t around = tau * side / sides;
        return unit_direction (Vec3 (libm::sin (polar) * libm::cos (around),
                                     libm::cos (polar),
                                     libm::sin (polar) * libm::sin (around)));
      };
      for (int r = 0; r < rings; ++r) {
        dl.color (r < rings / 2 ? top : bottom);
        for (int s = 0; s < sides; ++s) {
          const direction_t n00 = at (r, s), n01 = at (r, s + 1);
          const direction_t n10 = at (r + 1, s), n11 = at (r + 1, s + 1);
          const auto put = [&] (const direction_t& n) {
            dl.normal (n);
            dl.vertex (centre + shift (along (n, radius)));
          };
          put (n00);
          put (n10);
          put (n11);
          put (n00);
          put (n11);
          put (n01);
        }
      }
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
        0.8f * clamp_share (done.numerical_value_in (one));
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
      // Back over the shoulder, a whip forward, and down to the water as
      // the float flies out.
      rod.raise =
        age < 0.4f * u::s ? mix (0.6f * inclination[u::rad],
                                 1.95f * inclination[u::rad],
                                 band (0.0f * u::s, 0.4f * u::s, age))
        : age < 0.55f * u::s
          ? mix (1.95f * inclination[u::rad],
                 0.25f * inclination[u::rad],
                 ((age - 0.4f * u::s) / (0.15f * u::s)) * proportion[one])
          : mix (0.25f * inclination[u::rad],
                 0.55f * inclination[u::rad],
                 band (0.55f * u::s, 0.9f * u::s, age));
      const proportion_t flown =
        clamp_share (((age - 0.45f * u::s) / (cast_seconds - 0.45f * u::s))
                       .numerical_value_in (one));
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
    case Line::Phase::biting:
      // Pulled under, jerking.
      rod.raise = 0.48f * inclination[u::rad];
      rod.water =
        rod.water -
        shift (along (
          world_up,
          (0.12f + 0.04f * std::sin (17.0f * seconds_value (clock))) * u::m));
      rod.bend = (0.25f + 0.1f * std::sin (13.0f * seconds_value (clock))) *
                 proportion[one];
      rod.tight = 0.8f * proportion[one];
      break;
    case Line::Phase::playing:
      rod.raise = (0.95f + 0.12f * std::sin (4.7f * seconds_value (clock))) *
                  inclination[u::rad];
      rod.bend = (0.6f + 0.18f * std::sin (7.3f * seconds_value (clock))) *
                 proportion[one];
      rod.tight = 1.0f * proportion[one];
      rod.water = fish_in_water (line, now);
      rod.fish_on = true;
      rod.fish = line.fish;
      rod.wriggle = std::sin (9.0f * seconds_value (clock)) * wriggle[one];
      break;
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
    const proportion_t back = band (1.2f * u::rad, 1.9f * u::rad, raise);
    return k.shoulder[1] +
           shift (
             along (k.chest_forward, mix (0.36f * u::m, 0.12f * u::m, back))) +
           shift (along (k.chest_up, mix (-0.24f * u::m, 0.12f * u::m, back))) +
           shift (along (chest_right, 0.04f * u::m));
  }

  void draw_rod (render::DrawList& dl,
                 const AvatarSkeleton& k,
                 const RodPose& rod,
                 seconds_t time) {
    using namespace fishing_parts;
    const position_t hand = hand_grip (k, 1);
    // The rod points out over the water the line runs to, which need not
    // be the way the angler faces: one at a boat's helm casts over the
    // side.
    const direction_t ahead =
      unit_or (flat (rod.water - hand), unit_or (flat (k.forward), north));
    const direction_t right = unit_or (cross (world_up, ahead), east);
    const direction_t rod_way =
      unit_of (ahead * libm::cos (rod.raise) +
               world_up * libm::sin (rod.raise) + right * 0.10f);
    const position_t butt = hand - shift (along (rod_way, rod_butt));
    const position_t straight_tip =
      hand + shift (along (rod_way, rod_length - rod_butt));
    const position_t hang =
      straight_tip - shift (along (world_up, 0.45f * u::m));
    const position_t water_end = rod.water + shift (along (world_up, rod.arc));
    const position_t end = mix (hang, water_end, rod.out);

    // The rod bends toward what pulls it, and droops a little anyway.
    const displacement_t pull =
      square_off<displacement_t> (end - straight_tip, rod_way);
    const direction_t toward = unit_or (pull, -world_up);
    const proportion_t bend = 0.04f * proportion[one] + 0.30f * rod.bend;
    const meters_t bent = quantity_cast<isq::length> (bend * rod_length);
    constexpr int pieces = 8;
    position_t points[pieces + 1];
    for (int i = 0; i <= pieces; ++i) {
      const proportion_t s = static_cast<float> (i) / pieces * proportion[one];
      const float sv = s.numerical_value_in (one);
      points[i] = butt + shift (along (rod_way, rod_length * sv)) +
                  shift (along (toward, bent * sv * sv));
    }
    const position_t tip = points[pieces];

    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);
    // A cork grip, then the blank tapering to the tip.
    dl.color (0.62f, 0.48f, 0.30f);
    {
      const position_t grip[2] = {
        butt, hand + shift (along (rod_way, 0.08f * u::m))
      };
      strand (dl, grip, 2, 0.016f * u::m, 6);
    }
    dl.color (0.20f, 0.13f, 0.08f);
    for (int i = 1; i < pieces; ++i) {
      const proportion_t s = static_cast<float> (i) / pieces * proportion[one];
      strand (dl, points + i, 2, mix (0.010f * u::m, 0.004f * u::m, s), 5);
    }
    // The reel under the grip.
    dl.color (0.55f, 0.56f, 0.58f);
    {
      const position_t under = hand + shift (along (rod_way, 0.05f * u::m)) -
                               shift (along (world_up, 0.05f * u::m));
      const position_t spool[2] = {
        under - shift (along (right, 0.025f * u::m)),
        under + shift (along (right, 0.025f * u::m))
      };
      strand (dl, spool, 2, 0.032f * u::m, 8);
    }

    // The line, sagging as much as it is slack.
    constexpr int stretch = 14;
    position_t line[stretch + 1];
    const meters_t span = length_of (end - tip);
    const meters_t sag =
      (0.08f * (1.0f - rod.tight.numerical_value_in (one)) + 0.005f) * span;
    for (int i = 0; i <= stretch; ++i) {
      const proportion_t s = static_cast<float> (i) / stretch * proportion[one];
      const float sv = s.numerical_value_in (one);
      line[i] = mix (tip, end, s) -
                shift (along (world_up, sag * 4.0f * sv * (1.0f - sv)));
    }
    dl.color (0.86f, 0.88f, 0.84f);
    strand (dl, line, stretch + 1, 0.006f * u::m, 4);

    if (rod.fish_on) {
      // Out of the water it hangs from its mouth; in it, it heads away.
      const direction_t away = unit_or (flat (end - k.pelvis), ahead);
      const direction_t along_fish =
        unit_or (mix<direction_t> (-world_up, away, rod.out), away);
      const direction_t side = unit_or (cross (along_fish, world_up), right);
      const direction_t back =
        unit_or (mix<direction_t> (side * -1.0f, world_up, rod.out), world_up);
      draw_fish (dl,
                 rod.fish,
                 end,
                 along_fish,
                 back,
                 1.0f * scale_factor[one],
                 rod.wriggle);
    } else {
      // The float: red over white, with a little stem.
      const position_t bob = end + shift (along (world_up, 0.04f * u::m));
      ball (dl,
            bob,
            0.065f * u::m,
            DisplayColor (0.90f, 0.12f, 0.08f),
            DisplayColor (0.92f, 0.92f, 0.88f));
      dl.color (0.90f, 0.12f, 0.08f);
      const position_t stem[2] = {
        bob, bob + shift (along (world_up, 0.11f * u::m))
      };
      strand (dl, stem, 2, 0.008f * u::m, 4);
    }
    (void)time;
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
    const meters_t body =
      fish.length * size_scale.numerical_value_in (one) * 0.84f;
    const meters_t depth = fish.length * size_scale.numerical_value_in (one) *
                           look.depth.numerical_value_in (one);
    const meters_t width = depth * 0.42f;

    // The spine, wriggling more toward the tail.
    const auto spine = [&] (proportion_t u) {
      return mouth + shift (along (ahead, body * u.numerical_value_in (one))) +
             shift (along (side,
                           0.10f * body * wriggle_q.numerical_value_in (one) *
                             std::pow (u.numerical_value_in (one), 1.6f)));
    };
    // Its section's half height and half width, blunt at the nose and
    // narrowing to the tail's root.
    const auto girth = [&] (proportion_t u) {
      const scale_factor_t swell =
        (std::sqrt (std::max (u.numerical_value_in (one), 0.0f)) *
         std::pow (std::max (1.0f - u.numerical_value_in (one), 0.0f), 0.6f) /
         0.469f) *
        scale_factor[one];
      return (0.14f + 0.86f * swell.numerical_value_in (one) *
                        (1.0f - 0.1f * u.numerical_value_in (one))) *
             scale_factor[one];
    };
    constexpr int rings = 10;
    constexpr int sides = 10;
    const auto colour_at = [&] (proportion_t u,
                                radians_t a,
                                const direction_t& n) {
      const scale_factor_t upness =
        dot (n, back).numerical_value_in (one) * scale_factor[one];
      const proportion_t back_mix =
        band (-0.35f * scale_factor[one], 0.45f * scale_factor[one], upness);
      DisplayColor c =
        mix_display (look.belly,
                     look.back,
                     back_mix.numerical_value_in (one) * blend_weight[one]);
      if (look.bars && upness > -0.2f * scale_factor[one] &&
          libm::sin (u.numerical_value_in (one) * pi * 11.0f) > 0.45f &&
          u > 0.15f * proportion[one] && u < 0.9f * proportion[one])
        c = mix_display (
          c, DisplayColor (0.08f, 0.10f, 0.05f), 0.6f * blend_weight[one]);
      if ((look.spots || look.pale_spots) && u > 0.12f * proportion[one] &&
          upness > -0.3f * scale_factor[one]) {
        const auto cell =
          static_cast<std::uint32_t> (u.numerical_value_in (one) * 23.0f) *
            31U +
          static_cast<std::uint32_t> (radians_value ((a + pi) * 3.0f));
        if (hash_lane (fish.seed + cell, 7) < 0.28f)
          c = mix_display (c,
                           look.pale_spots ? DisplayColor (0.85f, 0.82f, 0.62f)
                                           : DisplayColor (0.10f, 0.07f, 0.05f),
                           0.55f * blend_weight[one]);
      }
      return cook (c, cooked);
    };
    proportion_t ring_u[rings + 1];
    position_t ring_center[rings + 1];
    scale_factor_t ring_girth[rings + 1];
    for (int r = 0; r <= rings; ++r) {
      ring_u[r] = static_cast<float> (r) / rings * proportion[one];
      ring_center[r] = spine (ring_u[r]);
      ring_girth[r] = girth (ring_u[r]);
    }
    radians_t side_angle[sides + 1];
    scale_factor_t side_cos[sides + 1];
    scale_factor_t side_sin[sides + 1];
    for (int s = 0; s <= sides; ++s) {
      side_angle[s] = tau * s / sides;
      side_cos[s] = libm::cos (side_angle[s]) * scale_factor[one];
      side_sin[s] = libm::sin (side_angle[s]) * scale_factor[one];
    }
    position_t ring_pos[rings + 1][sides + 1];
    direction_t ring_norm[rings + 1][sides + 1];
    for (int r = 0; r <= rings; ++r) {
      const proportion_t u = ring_u[r];
      const scale_factor_t g = ring_girth[r];
      for (int s = 0; s <= sides; ++s) {
        const scale_factor_t c = side_cos[s];
        const scale_factor_t sn = side_sin[s];
        ring_norm[r][s] = unit_or (
          side * (c.numerical_value_in (one) / meters_value (width)) +
            back * (sn.numerical_value_in (one) / meters_value (depth)) -
            ahead * (0.6f * (0.5f - u.numerical_value_in (one))),
          back);
        ring_pos[r][s] = ring_center[r] +
                         shift (along (side,
                                       c.numerical_value_in (one) * width *
                                         g.numerical_value_in (one))) +
                         shift (along (back,
                                       sn.numerical_value_in (one) * depth *
                                         g.numerical_value_in (one)));
      }
    }
    for (int r = 0; r < rings; ++r) {
      for (int s = 0; s < sides; ++s) {
        const auto put = [&] (int rr, int ss) {
          dl.color (colour_at (ring_u[rr], side_angle[ss], ring_norm[rr][ss]));
          dl.normal (ring_norm[rr][ss]);
          dl.vertex (ring_pos[rr][ss]);
        };
        put (r, s);
        put (r + 1, s);
        put (r + 1, s + 1);
        put (r, s);
        put (r + 1, s + 1);
        put (r, s + 1);
      }
    }
    // The tail, forked, and the fins on the back.
    dl.color (cook (look.fin, cooked));
    const auto fin =
      [&] (const position_t& a, const position_t& b, const position_t& c) {
        dl.normal (side);
        dl.vertex (a);
        dl.vertex (b);
        dl.vertex (c);
      };
    const position_t root = spine (1.0f * proportion[one]);
    const direction_t tail_along = unit_or (
      spine (1.0f * proportion[one]) - spine (0.9f * proportion[one]), ahead);
    const meters_t tail = 0.30f * body;
    const position_t fork = root + shift (along (tail_along, tail * 0.7f));
    fin (root,
         root + shift (along (tail_along, tail)) +
           shift (along (back, 0.55f * depth)),
         fork);
    fin (root,
         fork,
         root + shift (along (tail_along, tail)) -
           shift (along (back, 0.55f * depth)));
    const scale_factor_t sail = (look.sail ? 1.0f : 0.45f) * scale_factor[one];
    fin (spine (0.35f * proportion[one]) + shift (along (back, 0.45f * depth)),
         spine (0.40f * proportion[one]) +
           shift (along (
             back, depth * (0.5f + 0.5f * sail.numerical_value_in (one)))),
         spine ((look.sail ? 0.70f : 0.62f) * proportion[one]) +
           shift (along (back, 0.40f * depth)));
    // Pectorals by the gills.
    const auto aside =
      [&] (const direction_t& way, meters_t by, scale_factor_t more) {
        return shift (along (way, by) * more.numerical_value_in (one));
      };
    for (const int hand : { 1, -1 }) {
      const scale_factor_t sign = static_cast<float> (hand) * scale_factor[one];
      fin (spine (0.22f * proportion[one]) + aside (side, width, 0.8f * sign) -
             shift (along (back * 0.1f, depth)),
           spine (0.36f * proportion[one]) + aside (side, width, 1.9f * sign) -
             shift (along (back * 0.35f, depth)),
           spine (0.30f * proportion[one]) + aside (side, width, 0.8f * sign) -
             shift (along (back * 0.3f, depth)));
    }
    // An eye each side.
    dl.color (0.04f, 0.04f, 0.04f);
    for (const int hand : { 1, -1 }) {
      const scale_factor_t sign = static_cast<float> (hand) * scale_factor[one];
      const position_t eye = spine (0.09f * proportion[one]) +
                             aside (side, width, 0.75f * sign) +
                             shift (along (back, 0.22f * depth));
      const meters_t e = 0.10f * depth + 0.004f * u::m;
      dl.normal (side * sign.numerical_value_in (one));
      dl.vertex (eye + shift (along (back, e)));
      dl.vertex (eye + shift (along (ahead, e)));
      dl.vertex (eye - shift (along (back, e)));
      dl.vertex (eye + shift (along (back, e)));
      dl.vertex (eye - shift (along (back, e)));
      dl.vertex (eye - shift (along (ahead, e)));
    }
  }
}
