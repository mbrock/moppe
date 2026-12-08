#include <moppe/game/hens.hh>

#include <moppe/game/chick_model.hh>
#include <moppe/game/hen_model.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/game/rooster_model.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    namespace hen_parts {
      constexpr radians_t turn = 6.28318531f * u::rad;
      const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
      const direction_t east = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));

      // What moves a place by an offset (docs/typed-quantities.md).
      auto shift (const displacement_t& d) {
        return quantity_cast<isq::position_vector> (d);
      }

      // The way `v` points; it must have some length.
      template <Quantity Q>
      direction_t unit_of (const Q& v) {
        return unit_direction (normalized (v.numerical_value_ref_in (Q::unit)));
      }

      // The way round the up axis `a` turns from east.
      direction_t compass (radians_t a) {
        return unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
      }

      // The whole laps of the world from `at` toward the copy of it
      // nearest `eye`.
      displacement_t laps_toward (const position_t& at,
                                  const position_t& eye,
                                  const plan_extent_t& period) {
        return displacement (
          Vec3 (terrain::whole_periods (meters_value (x_of (eye) - x_of (at)),
                                        meters_value (x_of (period))),
                0.0f,
                terrain::whole_periods (meters_value (z_of (eye) - z_of (at)),
                                        meters_value (z_of (period)))));
      }

      std::uint32_t hash (std::uint32_t a, std::uint32_t b) {
        std::uint32_t h = a * 0x9e3779b1u ^ (b + 0x7f4a7c15u);
        h ^= h >> 16;
        h *= 0x85ebca6bu;
        h ^= h >> 13;
        h *= 0xc2b2ae35u;
        h ^= h >> 16;
        return h;
      }

      proportion_t unit (std::uint32_t a, std::uint32_t b) {
        return static_cast<float> (hash (a, b) >> 8) * (1.0f / 16777216.0f) *
               proportion[one];
      }

      direction_t forward_of (heading_t heading) {
        return unit_direction (
          Vec3 (libm::sin (heading), 0.0f, libm::cos (heading)));
      }

      heading_t heading_of (const plan_displacement_t& d) {
        return std::atan2 (meters_value (x_of (d)), meters_value (z_of (d))) *
               heading[u::rad];
      }

      // From one place to another, seen from above.
      plan_displacement_t plan_between (const position_t& from,
                                        const position_t& to) {
        return plan (to) - plan (from);
      }

      // Brought down to the floor of the barn's frame.
      displacement_t on_floor (const displacement_t& d) {
        return displacement (
          Vec3 (meters_value (x_of (d)), 0.0f, meters_value (z_of (d))));
      }

      // Where the birds go, in the barn's frame (tools/figure/farm.py):
      // the floor between the stalls and the doors, the hens' corner by
      // the nest boxes, and the yard beyond the ramp; and the way between
      // them, through the doorway and down the ramp.
      struct Area {
        meters_t x0, x1, z0, z1;
      };
      constexpr Area walkway {
        -5.3f * u::m, 5.3f * u::m, -0.4f * u::m, 3.4f * u::m
      };
      constexpr Area corner {
        -5.15f * u::m, -3.8f * u::m, -3.3f * u::m, -0.4f * u::m
      };
      constexpr Area yard {
        -8.0f * u::m, 8.0f * u::m, 6.9f * u::m, 12.0f * u::m
      };
      const displacement_t door_in = displacement (Vec3 (0.0f, 0.0f, 3.5f));
      const displacement_t ramp_foot = displacement (Vec3 (0.0f, 0.0f, 6.4f));
      // Where a mother hen settles with her brood for the night.
      const displacement_t brood = displacement (Vec3 (-4.3f, 0.0f, -2.0f));
      // The two perches: their height in the barn's frame and their z.
      constexpr meters_t perch_y[2] = { 1.05f * u::m, 1.35f * u::m };
      constexpr meters_t perch_z[2] = { -3.25f * u::m, -3.6f * u::m };
      constexpr meters_t roost_below_z = -2.75f * u::m;

      bool in (const Area& a, const displacement_t& p) {
        const meters_t x = x_of (p);
        const meters_t z = z_of (p);
        return x >= a.x0 && x <= a.x1 && z >= a.z0 && z <= a.z1;
      }

      displacement_t clamp_to (const Area& a, const displacement_t& p) {
        return displacement (
          Vec3 (meters_value (std::clamp (x_of (p), a.x0, a.x1)),
                meters_value (y_of (p)),
                meters_value (std::clamp (z_of (p), a.z0, a.z1))));
      }

      // A point of an area, `across` of the way over it in x and `deep`
      // of the way in z.
      displacement_t
      somewhere (const Area& a, proportion_t across, proportion_t deep) {
        return displacement (Vec3 (
          meters_value (a.x0 + (a.x1 - a.x0) * across.numerical_value_in (one)),
          0.0f,
          meters_value (a.z0 + (a.z1 - a.z0) * deep.numerical_value_in (one))));
      }

      position_t to_world (const Coop& c, const displacement_t& local) {
        return position (c.frame.transform_point (displacement_value (local)));
      }

      displacement_t to_local (const Coop& c, const position_t& world) {
        const position_t origin = position (c.frame.transform_point (Vec3 ()));
        const direction_t x =
          unit_direction (c.frame.transform_vector (Vec3 (1, 0, 0)));
        const direction_t z =
          unit_direction (c.frame.transform_vector (Vec3 (0, 0, 1)));
        const displacement_t d =
          quantity_cast<isq::displacement> (world - origin);
        return displacement (
          Vec3 (meters_value (quantity_cast<isq::length> (dot (d, x))),
                meters_value (y_of (d)),
                meters_value (quantity_cast<isq::length> (dot (d, z)))));
      }

      meters_t stride_of (Bird::Kind kind) {
        return (kind == Bird::Kind::chick ? 0.05f : 0.11f) * u::m;
      }

      speed_t pace_of (Bird::Kind kind) {
        return (kind == Bird::Kind::chick     ? 0.55f
                : kind == Bird::Kind::rooster ? 0.5f
                                              : 0.42f) *
               u::m / u::s;
      }
    }
  }

  std::vector<Bird> plan_birds (std::span<const Coop> coops,
                                std::uint32_t seed) {
    using namespace hen_parts;
    std::vector<Bird> birds;
    for (std::size_t c = 0; c < coops.size (); ++c) {
      const Coop& coop = coops[c];
      const std::uint32_t h = hash (seed, static_cast<std::uint32_t> (c));
      int adult = 0;
      const auto add = [&] (Bird::Kind kind, bool outside, int mother) {
        const std::uint32_t s =
          hash (h, static_cast<std::uint32_t> (birds.size ()));
        Bird b;
        b.kind = kind;
        b.seed = s;
        b.coop = static_cast<std::uint32_t> (c);
        b.outside = outside;
        const displacement_t spot =
          outside ? somewhere (yard, unit (s, 1), unit (s, 2))
                  : somewhere (walkway, unit (s, 1), unit (s, 2));
        const displacement_t local =
          displacement (Vec3 (displacement_value (spot)[0],
                              outside ? 0.0f : 0.34f,
                              displacement_value (spot)[2]));
        b.mother = mother;
        if (mother >= 0) {
          const Bird& m = birds[mother];
          const radians_t a = turn * unit (s, 3).numerical_value_in (one);
          b.position = m.position + shift (along (compass (a), 0.3f * u::m));
          b.outside = m.outside;
        } else {
          b.position = to_world (coop, local);
        }
        b.heading =
          quantity_cast<heading> (turn * unit (s, 4).numerical_value_in (one));
        b.left = (1.0f + 5.0f * unit (s, 5).numerical_value_in (one)) * u::s;
        if (kind != Bird::Kind::chick) {
          const int pole = adult % 2;
          b.roost = displacement (Vec3 (-5.5f + 0.55f * (adult / 2),
                                        meters_value (perch_y[pole]) + 0.02f,
                                        meters_value (perch_z[pole])));
          ++adult;
        }
        birds.push_back (b);
        return static_cast<int> (birds.size () - 1);
      };
      add (Bird::Kind::rooster, true, -1);
      for (int k = 0; k < 5; ++k)
        add (Bird::Kind::hen, k % 2 == 0, -1);
      // A hen who sat on a clutch of her own, and what hatched.
      const int mother = add (Bird::Kind::hen, true, -1);
      const int brood_size =
        3 + static_cast<int> (unit (h, 77).numerical_value_in (one) * 3.0f);
      for (int k = 0; k < brood_size; ++k)
        add (Bird::Kind::chick, true, mother);
    }
    return birds;
  }

  void Hens::rebuild (std::vector<Coop> coops, std::vector<Bird> birds) {
    m_coops = std::move (coops);
    m_birds = std::move (birds);
    m_random.resize (m_birds.size ());
    for (std::size_t i = 0; i < m_birds.size (); ++i)
      m_random[i] = m_birds[i].seed | 1u;
  }

  proportion_t Hens::rand (std::uint32_t& state) const {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float> (state >> 8) * (1.0f / 16777216.0f) *
           proportion[one];
  }

  // What next: by day pecking about, a walk to somewhere else in the
  // barn or the yard, or out or in through the doors; at dusk in and up
  // onto the perch.
  void Hens::choose (Bird& b, const AnimalGround& g, bool night) {
    using namespace hen_parts;
    std::uint32_t& r = m_random[&b - m_birds.data ()];
    const Coop& coop = m_coops[b.coop];
    const displacement_t here = to_local (coop, b.position);
    const bool has_brood = std::ranges::any_of (m_birds, [&] (const Bird& o) {
      return o.mother == &b - m_birds.data ();
    });
    const auto go = [&] (const displacement_t& goal, bool outside) {
      b.ways = 0;
      if (b.outside && !outside) {
        b.way[b.ways++] = ramp_foot;
        b.way[b.ways++] = door_in;
      } else if (!b.outside && outside) {
        b.way[b.ways++] = door_in;
        b.way[b.ways++] = ramp_foot;
      }
      b.way[b.ways++] = goal;
      b.outside = outside;
      b.doing = Bird::Doing::walking;
      b.left = 40.0f * u::s;
    };
    if (b.kind == Bird::Kind::chick) {
      b.doing = rand (r) < 0.7f * proportion[one] ? Bird::Doing::pecking
                                                  : Bird::Doing::standing;
      b.left = (1.0f + 3.0f * rand (r).numerical_value_in (one)) * u::s;
      return;
    }
    if (night) {
      const displacement_t base =
        has_brood ? brood
                  : displacement (Vec3 (meters_value (x_of (b.roost)),
                                        0.0f,
                                        meters_value (roost_below_z)));
      const displacement_t flat = on_floor (here);
      if (!b.outside && (flat - base).magnitude () < 0.3f * u::m) {
        b.doing = has_brood ? Bird::Doing::standing : Bird::Doing::roosting;
        b.left = 30.0f * u::s;
        return;
      }
      go (base, false);
      return;
    }
    const proportion_t u = rand (r);
    if (u < 0.5f * proportion[one]) {
      b.doing = Bird::Doing::pecking;
      b.left = (3.0f + 7.0f * rand (r).numerical_value_in (one)) * u::s;
    } else if (u < 0.62f * proportion[one]) {
      b.doing = Bird::Doing::standing;
      b.left = (1.5f + 3.0f * rand (r).numerical_value_in (one)) * u::s;
    } else {
      // Somewhere else: as often out as in, a mother most often out.
      const bool outside =
        u < 0.82f * proportion[one]
          ? b.outside
          : rand (r) < (has_brood ? 0.8f : 0.55f) * proportion[one];
      const displacement_t goal = outside ? somewhere (yard, rand (r), rand (r))
                                  : rand (r) < 0.25f * proportion[one]
                                    ? somewhere (corner, rand (r), rand (r))
                                    : somewhere (walkway, rand (r), rand (r));
      if (outside) {
        const position_t at = to_world (coop, goal);
        if (!g.dry (plan (at))) {
          b.doing = Bird::Doing::pecking;
          b.left = 2.0f * u::s;
          return;
        }
      }
      go (goal, outside);
    }
  }

  void Hens::step (const AnimalGround& g,
                   std::span<const Presence> presences,
                   const position_t& focus,
                   meters_t reach,
                   hours_t hour,
                   seconds_t interval) {
    using namespace hen_parts;
    if (!std::isfinite (seconds_value (interval)) || interval <= seconds_t {} ||
        !std::isfinite (meters_value (reach)) || reach < 0.0f * u::m)
      return;
    const bool night = hour >= 19.3f * si::hour || hour < 6.2f * si::hour;
    for (std::size_t i = 0; i < m_birds.size (); ++i) {
      Bird& b = m_birds[i];
      if (b.coop >= m_coops.size ())
        continue;
      const plan_displacement_t off =
        terrain::torus_offset (plan (focus), plan (b.position), g.period);
      if (x_of (off) * x_of (off) + z_of (off) * z_of (off) > reach * reach)
        continue;
      const Coop& coop = m_coops[b.coop];
      std::uint32_t& r = m_random[i];
      b.left -= interval;

      // Up on the perch for the night, until the morning.
      if (b.doing == Bird::Doing::roosting) {
        b.perch =
          std::clamp (b.perch + (night ? 1.6f : -1.6f) *
                                  seconds_value (interval) * proportion[one],
                      0.0f * proportion[one],
                      1.0f * proportion[one]);
        position_t below =
          to_world (coop,
                    displacement (Vec3 (meters_value (x_of (b.roost)),
                                        0.0f,
                                        meters_value (roost_below_z))));
        below = terrain::at_elevation (plan (below), g.ground (plan (below)));
        const position_t above = to_world (coop, b.roost);
        b.position =
          below + shift (quantity_cast<isq::displacement> (above - below) *
                         b.perch.numerical_value_in (one));
        const plan_displacement_t face = plan_between (
          to_world (
            coop,
            displacement (Vec3 (meters_value (x_of (b.roost)), 0.0f, -1.0f))),
          to_world (
            coop,
            displacement (Vec3 (meters_value (x_of (b.roost)), 0.0f, 0.0f))));
        b.heading = heading_of (face);
        b.peck =
          std::max (0.0f * proportion[one],
                    b.peck - 3.0f * seconds_value (interval) * proportion[one]);
        if (!night && b.perch <= 0.0f * proportion[one]) {
          b.doing = Bird::Doing::standing;
          b.left = (1.0f + rand (r).numerical_value_in (one)) * u::s;
        }
        continue;
      }

      // Someone stepping among them sends them scurrying off.
      for (const Presence& p : presences) {
        const plan_displacement_t d = terrain::torus_offset (
          plan (p.position), plan (b.position), g.period);
        const meters_t near =
          (b.kind == Bird::Kind::chick ? 1.0f : 1.4f) * u::m;
        const square_meters_t d2 = x_of (d) * x_of (d) + z_of (d) * z_of (d);
        if (d2 < near * near && b.doing != Bird::Doing::scurrying) {
          const direction_t away =
            d2 > 1e-6f * u::m2
              ? unit_direction (lift (normalized (plan_value (d))))
              : east;
          const displacement_t goal = on_floor (
            to_local (coop, b.position + shift (along (away, 2.5f * u::m))));
          const displacement_t here = to_local (coop, b.position);
          b.way[0] = b.outside           ? clamp_to (yard, goal)
                     : in (corner, here) ? clamp_to (corner, goal)
                                         : clamp_to (walkway, goal);
          b.ways = 1;
          b.doing = Bird::Doing::scurrying;
          b.left = 2.5f * u::s;
        }
      }

      // A chick keeps at its mother's heels.
      if (b.mother >= 0 &&
          static_cast<std::size_t> (b.mother) < m_birds.size () &&
          b.doing != Bird::Doing::scurrying) {
        const Bird& m = m_birds[b.mother];
        const radians_t a = turn * unit (b.seed, 9).numerical_value_in (one) +
                            0.3f * std::sin (seconds_value (b.left)) * u::rad;
        const meters_t follow_r =
          (0.25f + 0.3f * unit (b.seed, 10).numerical_value_in (one)) * u::m;
        const position_t near =
          m.position + shift (along (compass (a), follow_r));
        b.outside = m.outside;
        if (length (plan_between (b.position, near)) > 0.35f * u::m) {
          b.way[0] = to_local (coop, near);
          b.ways = 1;
          b.doing = Bird::Doing::walking;
        } else if (b.doing == Bird::Doing::walking) {
          b.ways = 0;
          b.doing = Bird::Doing::pecking;
          b.left = (1.0f + 2.0f * rand (r).numerical_value_in (one)) * u::s;
        }
      }

      if (b.left < seconds_t {} ||
          (b.ways == 0 && (b.doing == Bird::Doing::walking ||
                           b.doing == Bird::Doing::scurrying)))
        choose (b, g, night);
      // Dusk overtakes whatever it was about.
      if (night && b.kind != Bird::Kind::chick &&
          b.doing != Bird::Doing::walking && b.doing != Bird::Doing::roosting &&
          b.doing != Bird::Doing::scurrying && b.left > 3.0f * u::s)
        b.left = std::min (b.left, 0.5f * u::s);

      speed_t speed {};
      heading_t face = b.heading;
      proportion_t peck = 0.0f * proportion[one];
      switch (b.doing) {
      case Bird::Doing::walking:
      case Bird::Doing::scurrying: {
        if (b.ways == 0)
          break;
        const plan_displacement_t to =
          plan_between (b.position, to_world (coop, b.way[0]));
        const meters_t d = length (to);
        if (d < 0.15f * u::m) {
          for (int k = 1; k < b.ways; ++k)
            b.way[k - 1] = b.way[k];
          --b.ways;
          break;
        }
        face = heading_of (to);
        speed = b.doing == Bird::Doing::scurrying ? 1.7f * u::m / u::s
                                                  : pace_of (b.kind);
        if (b.mother >= 0)
          speed = std::min (1.2f, 0.4f + 1.2f * meters_value (d)) * u::m / u::s;
        break;
      }
      case Bird::Doing::pecking: {
        // Head down to the ground in quick dabs, a step or two between.
        const scale_factor_t beat_p =
          (seconds_value (b.left) * 1.9f +
           3.0f * unit (b.seed, 11).numerical_value_in (one)) *
          scale_factor[one];
        const proportion_t beat =
          (beat_p.numerical_value_in (one) -
           std::floor (beat_p.numerical_value_in (one))) *
          proportion[one];
        peck = (beat < 0.45f * proportion[one] ? 1.0f : 0.0f) * proportion[one];
        const scale_factor_t shuffle_p =
          (seconds_value (b.left) * 0.37f) * scale_factor[one];
        const proportion_t shuffle =
          (shuffle_p.numerical_value_in (one) -
           std::floor (shuffle_p.numerical_value_in (one))) *
          proportion[one];
        if (shuffle < 0.12f * proportion[one])
          speed = 0.2f * u::m / u::s;
        face = b.heading +
               0.8f * std::sin (seconds_value (b.left) * 0.6f + b.seed % 17) *
                 u::rad;
        break;
      }
      case Bird::Doing::standing:
      case Bird::Doing::roosting:
        break;
      }
      const radians_t delta_heading =
        std::remainder ((face - b.heading).numerical_value_in (u::rad),
                        radians_value (turn)) *
        u::rad;
      b.heading += std::clamp<radians_t> (delta_heading,
                                          -5.0f * (u::rad / u::s) * interval,
                                          5.0f * (u::rad / u::s) * interval);
      if (abs (delta_heading) > 1.2f * u::rad)
        speed *= 0.3f;
      b.speed += std::clamp<speed_t> (speed - b.speed,
                                      -6.0f * (u::m / pow<2> (u::s)) * interval,
                                      6.0f * (u::m / pow<2> (u::s)) * interval);
      b.peck += std::clamp (peck - b.peck,
                            -9.0f * seconds_value (interval) * proportion[one],
                            9.0f * seconds_value (interval) * proportion[one]);
      if (b.speed > 1e-3f * u::m / u::s) {
        position_t next = b.position + shift (along (forward_of (b.heading),
                                                     b.speed * interval));
        if (g.clear)
          next = g.clear (next,
                          (b.kind == Bird::Kind::chick ? 0.05f : 0.11f) * u::m);
        b.gait +=
          (quantity_cast<isq::displacement> (next - b.position).magnitude () /
           stride_of (b.kind))
            .numerical_value_in (one) *
          isq::rotation[one];
        b.gait = fmod (b.gait, 1024.0f * isq::rotation[one]);
        b.position = next;
      }
      b.position =
        terrain::at_elevation (plan (b.position), g.ground (plan (b.position)));
    }
  }

  // -- drawing ------------------------------------------------------

  namespace {
    namespace hen_parts {
      struct BirdTiers {
        std::array<const model_mesh::Mesh*, 3> tier;
      };

      struct BirdBuild {
        BirdTiers body, head, leg;
        displacement_t neck, hip;
      };

      const BirdBuild& build_of (Bird::Kind kind) {
        static const BirdBuild builds[3] = {
          { { { &hen_model::body,
                &hen_model::body_mid,
                &hen_model::body_far } },
            { { &hen_model::head,
                &hen_model::head_mid,
                &hen_model::head_far } },
            { { &hen_model::leg, &hen_model::leg_mid, &hen_model::leg_far } },
            displacement (hen_model::neck),
            displacement (hen_model::hip) },
          { { { &rooster_model::body,
                &rooster_model::body_mid,
                &rooster_model::body_far } },
            { { &rooster_model::head,
                &rooster_model::head_mid,
                &rooster_model::head_far } },
            { { &rooster_model::leg,
                &rooster_model::leg_mid,
                &rooster_model::leg_far } },
            displacement (rooster_model::neck),
            displacement (rooster_model::hip) },
          { { { &chick_model::body,
                &chick_model::body_mid,
                &chick_model::body_far } },
            { { &chick_model::head,
                &chick_model::head_mid,
                &chick_model::head_far } },
            { { &chick_model::leg,
                &chick_model::leg_mid,
                &chick_model::leg_far } },
            displacement (chick_model::neck),
            displacement (chick_model::hip) },
        };
        return builds[static_cast<int> (kind)];
      }

      struct BirdTierMeshes {
        render::MeshPtr body, head, leg;
      };

      struct BirdMeshes {
        std::array<BirdTierMeshes, 3> tier;
      };

      constexpr meters_t bird_detail = 0.012f * u::m;

      int bird_tier (meters_t distance, magnitude_t focal) {
        if (focal <= 0.0f * one)
          return 0;
        const magnitude_t pixels =
          bird_detail * focal / std::max (distance, 0.5f * u::m);
        if (pixels >= 1.0f * one)
          return 0;
        return 3.0f * pixels >= 1.0f * one ? 1 : 2;
      }
    }
  }

  void render_birds (render::Renderer& r,
                     std::span<const Bird> birds,
                     const position_t& camera,
                     const direction_t& forward,
                     seconds_t time,
                     meters_t reach,
                     const plan_extent_t& period,
                     std::uint64_t motion_base) {
    using namespace hen_parts;
    if (birds.empty ())
      return;
    static constexpr int bird_meshes_key = 0;
    const auto& meshes = r.cached_resource<std::array<BirdMeshes, 3>> (
      &bird_meshes_key, [] (render::Renderer& renderer) {
        std::array<BirdMeshes, 3> out;
        for (int k = 0; k < 3; ++k) {
          const BirdBuild& b = build_of (static_cast<Bird::Kind> (k));
          for (int t = 0; t < 3; ++t)
            out[k].tier[t] = { model_mesh::bake (renderer, *b.body.tier[t]),
                               model_mesh::bake (renderer, *b.head.tier[t]),
                               model_mesh::bake (renderer, *b.leg.tier[t]) };
        }
        return out;
      });
    const magnitude_t focal = r.scene_focal_pixels () * one;
    // Which way of turning about x brings the beak down.
    const scale_factor_t down =
      (Mat4::rotation (0.3f * u::rad, direction_value (east))
             .transform_vector (Vec3 (0, 0, 1))[1] < 0.0f
         ? 1.0f
         : -1.0f) *
      scale_factor[one];
    for (std::size_t i = 0; i < birds.size (); ++i) {
      const Bird& b = birds[i];
      const displacement_t lap = laps_toward (b.position, camera, period);
      const position_t at_world = b.position + shift (lap);
      const displacement_t to = at_world - camera;
      if (dot (to, to) > reach * reach ||
          quantity_cast<isq::length> (dot (to, forward)) < -1.0f * u::m)
        continue;
      if (!r.in_scene (at_world, 1.0f * u::m))
        continue;
      const meters_t distance = to.magnitude ();
      const BirdBuild& build = build_of (b.kind);
      const BirdTierMeshes& m =
        meshes[static_cast<int> (b.kind)].tier[bird_tier (distance, focal)];
      const direction_t f = forward_of (b.heading);
      const direction_t left = quantity_cast<direction> (cross (up, f));
      const proportion_t walking =
        std::min (1.0f, speed_value (b.speed) / 0.4f) * proportion[one];
      const radians_t phase = turn * b.gait.numerical_value_in (one);
      // A little bob at each step, and a crow's stretch now and then.
      const meters_t bob = 0.008f * walking.numerical_value_in (one) *
                           std::abs (libm::sin (phase)) * u::m;
      const Mat4 frame =
        Mat4::translation (
          position_value (b.position + shift (lap) + shift (along (up, bob)))) *
        Mat4::basis (
          direction_value (left), direction_value (up), direction_value (f));
      std::uint64_t id = motion_base ? motion_base + i * 8 : 0;
      const auto draw = [&] (const render::Mesh& mesh, const Mat4& at) {
        r.draw_mesh (mesh, at, id ? ++id : 0);
      };
      draw (*m.body, frame);
      // The head dabs down to peck; walking, it bobs back and forth.
      const radians_t stretch =
        (b.kind == Bird::Kind::rooster && b.doing == Bird::Doing::standing
           ? -0.35f *
               std::max (0.0f,
                         std::sin (seconds_value (time) * 0.7f + b.seed % 13))
           : 0.0f) *
        u::rad;
      const radians_t pitch =
        down.numerical_value_in (one) *
        (1.15f * b.peck.numerical_value_in (one) +
         0.18f * walking.numerical_value_in (one) * libm::sin (2.0f * phase) +
         radians_value (stretch)) *
        u::rad;
      const radians_t glance =
        (b.doing == Bird::Doing::standing
           ? 0.6f * std::sin (seconds_value (time) * 1.3f + b.seed % 29)
           : 0.0f) *
        u::rad;
      draw (*m.head,
            frame * Mat4::translation (displacement_value (build.neck)) *
              Mat4::rotation (glance, direction_value (up)) *
              Mat4::rotation (pitch, direction_value (east)));
      // The legs swing in turn about the hips.
      for (int side = 0; side < 2; ++side) {
        const radians_t swing =
          down.numerical_value_in (one) * -0.55f *
          walking.numerical_value_in (one) *
          libm::sin (phase + side * 3.14159265f * u::rad) * u::rad;
        const displacement_t hip =
          side == 0 ? build.hip
                    : displacement (Vec3 (-meters_value (x_of (build.hip)),
                                          meters_value (y_of (build.hip)),
                                          meters_value (z_of (build.hip))));
        draw (*m.leg,
              frame * Mat4::translation (displacement_value (hip)) *
                Mat4::rotation (swing, direction_value (east)));
      }
    }
  }

  // -- eggs ---------------------------------------------------------

  std::vector<NestState>
  first_eggs (std::size_t nests, clock_time_t hours, std::uint32_t seed) {
    using namespace hen_parts;
    std::vector<NestState> out (nests);
    for (std::size_t k = 0; k < nests; ++k) {
      const auto n = static_cast<std::uint32_t> (k);
      out[k].eggs = static_cast<std::uint8_t> (1 + (hash (seed, n) & 1u));
      out[k].next_lay =
        hours +
        (1.0 + 4.0 * unit (seed ^ 0x9e57u, n).numerical_value_in (one)) *
          si::hour;
    }
    return out;
  }

  void lay_eggs (std::span<NestState> states,
                 clock_time_t hours,
                 std::uint32_t seed) {
    using namespace hen_parts;
    for (std::size_t k = 0; k < states.size (); ++k) {
      NestState& s = states[k];
      // However quickly the hours have run, each lay in its turn.
      for (int guard = 0; s.next_lay <= hours && guard < 8; ++guard) {
        if (s.eggs < nest_holds)
          ++s.eggs;
        const auto n =
          static_cast<std::uint32_t> (hours_since_midnight (s.next_lay) * 7.0);
        s.next_lay +=
          (3.5 + 3.0 * unit (seed + static_cast<std::uint32_t> (k), n)
                         .numerical_value_in (one)) *
          si::hour;
      }
      if (s.next_lay <= hours)
        s.next_lay = hours + 3.5 * si::hour;
    }
  }

  std::optional<std::size_t>
  nest_within_reach (std::span<const Nest> nests,
                     std::span<const NestState> states,
                     const position_t& feet,
                     const direction_t& heading,
                     const plan_extent_t& period) {
    std::optional<std::size_t> found;
    square_meters_t best = 1.3f * 1.3f * u::m * u::m;
    const plan_direction_t facing = [&] {
      const Vec2 flat = plan (direction_value (heading));
      return plan_unit_direction (length2 (flat) > 1e-6f ? normalized (flat)
                                                         : Vec2 (0, 1));
    }();
    for (std::size_t k = 0; k < nests.size () && k < states.size (); ++k) {
      if (states[k].eggs == 0)
        continue;
      const displacement_t reach =
        quantity_cast<isq::displacement> (nests[k].at - feet);
      if (abs (y_of (reach)) > 1.6f * u::m)
        continue;
      const plan_displacement_t d =
        terrain::minimum_image (plan (reach), period);
      const square_meters_t d2 = x_of (d) * x_of (d) + z_of (d) * z_of (d);
      if (d2 >= best ||
          (d2 > 0.04f * u::m * u::m &&
           dot (plan_value (d), plan_value (facing)) * u::m < 0.2f * sqrt (d2)))
        continue;
      best = d2;
      found = k;
    }
    return found;
  }

  void draw_egg (render::DrawList& dl,
                 const position_t& at,
                 const direction_t& along_way,
                 std::uint32_t seed) {
    using namespace hen_parts;
    // A blommehöna's egg is cream, now and then a little tinted.
    const proportion_t tint = unit (seed, 1);
    const scale_factor_t tv = tint.numerical_value_in (one) * scale_factor[one];
    dl.color (0.93f - 0.05f * tv.numerical_value_in (one),
              0.89f - 0.09f * tv.numerical_value_in (one),
              0.80f - 0.14f * tv.numerical_value_in (one));
    const direction_t a =
      length2 (direction_value (along_way)) > 1e-6f ? unit_of (along_way) : up;
    const direction_t u =
      unit_of (cross (a, std::abs (direction_value (a)[1]) < 0.9f ? up : east));
    const direction_t v = quantity_cast<direction> (cross (a, u));
    constexpr int slices = 10, stacks = 7;
    constexpr meters_t half = 0.04f * u::m, round = 0.029f * u::m;
    std::array<direction_t, slices> radials {};
    for (int i = 0; i < slices; ++i) {
      const radians_t s = turn * i / slices;
      radials[static_cast<std::size_t> (i)] =
        u * libm::cos (s) + v * libm::sin (s);
    }
    std::array<std::array<position_t, slices>, stacks + 1> grid_p {};
    std::array<std::array<direction_t, slices>, stacks + 1> grid_n {};
    for (int j = 0; j <= stacks; ++j) {
      const radians_t t = 3.14159265f * u::rad * j / stacks;
      // Fuller at the blunt end.
      const scale_factor_t c = libm::cos (t) * scale_factor[one];
      const scale_factor_t st = libm::sin (t) * scale_factor[one];
      const meters_t w = round * st.numerical_value_in (one) *
                         (1.0f + 0.12f * c.numerical_value_in (one));
      const position_t axis_at =
        at + shift (along (a, half * c.numerical_value_in (one)));
      const scale_factor_t slope = st.numerical_value_in (one) *
                                   (half / round).numerical_value_in (one) *
                                   scale_factor[one];
      for (int i = 0; i < slices; ++i) {
        const std::size_t si = static_cast<std::size_t> (i);
        const std::size_t sj = static_cast<std::size_t> (j);
        grid_n[sj][si] = unit_of (radials[si] * slope.numerical_value_in (one) +
                                  a * c.numerical_value_in (one));
        grid_p[sj][si] = axis_at + shift (along (radials[si], w));
      }
    }
    for (int j = 0; j < stacks; ++j) {
      const std::size_t j0 = static_cast<std::size_t> (j);
      const std::size_t j1 = static_cast<std::size_t> (j + 1);
      for (int i = 0; i < slices; ++i) {
        const std::size_t i0 = static_cast<std::size_t> (i);
        const std::size_t i1 = static_cast<std::size_t> ((i + 1) % slices);
        dl.normal (grid_n[j0][i0]);
        dl.vertex (grid_p[j0][i0]);
        dl.normal (grid_n[j1][i0]);
        dl.vertex (grid_p[j1][i0]);
        dl.normal (grid_n[j1][i1]);
        dl.vertex (grid_p[j1][i1]);
        dl.normal (grid_n[j0][i0]);
        dl.vertex (grid_p[j0][i0]);
        dl.normal (grid_n[j1][i1]);
        dl.vertex (grid_p[j1][i1]);
        dl.normal (grid_n[j0][i1]);
        dl.vertex (grid_p[j0][i1]);
      }
    }
  }

  void draw_fried_egg (render::DrawList& dl,
                       const position_t& at,
                       radians_t yaw,
                       quantity<doneness[one], float> cooked_q,
                       std::uint32_t seed) {
    using namespace hen_parts;
    // The white spreads and sets, browning lacy at its edge, then burns.
    const proportion_t done =
      std::clamp (cooked_q.numerical_value_in (one), 0.0f, 1.0f) *
      proportion[one];
    const proportion_t burnt =
      std::clamp (cooked_q.numerical_value_in (one) - 1.0f, 0.0f, 1.0f) *
      proportion[one];
    const DisplayColor raw (0.80f, 0.80f, 0.74f);
    const DisplayColor set (0.97f, 0.96f, 0.91f);
    const DisplayColor brown (0.62f, 0.42f, 0.18f);
    const DisplayColor black (0.10f, 0.08f, 0.06f);
    const auto white = [&] (proportion_t edge) {
      DisplayColor c = mix_display (
        raw, set, done.numerical_value_in (one) * blend_weight[one]);
      const blend_weight_t lace = edge.numerical_value_in (one) *
                                  done.numerical_value_in (one) * 0.8f *
                                  blend_weight[one];
      c = mix_display (c, brown, lace);
      return mix_display (c,
                          black,
                          burnt.numerical_value_in (one) *
                            (0.5f + 0.5f * edge.numerical_value_in (one)) *
                            blend_weight[one]);
    };
    constexpr int rim = 14;
    const meters_t spread =
      (0.042f + 0.012f * done.numerical_value_in (one)) * u::m;
    const auto edge = [&] (int i) {
      const radians_t a = yaw + turn * i / rim;
      const meters_t r =
        spread *
        (0.8f + 0.35f * unit (seed, static_cast<std::uint32_t> (i % rim))
                          .numerical_value_in (one));
      return at + shift (along (compass (a), r));
    };
    dl.normal (up);
    for (int i = 0; i < rim; ++i) {
      dl.color (white (0.0f * proportion[one]));
      dl.vertex (at + shift (along (up, 0.006f * u::m)));
      dl.color (white (1.0f * proportion[one]));
      dl.vertex (edge (i + 1));
      dl.vertex (edge (i));
    }
    // The yolk, a low dome a little off the middle.
    const position_t yolk = at + shift (along (compass (yaw), 0.008f * u::m)) +
                            shift (along (up, 0.004f * u::m));
    const DisplayColor yolk_col =
      mix_display (DisplayColor (0.98f, 0.64f, 0.10f),
                   DisplayColor (0.92f, 0.70f, 0.30f),
                   0.6f * done.numerical_value_in (one) * blend_weight[one]);
    const scale_factor_t char_keep =
      (1.0f - 0.8f * burnt.numerical_value_in (one)) * scale_factor[one];
    dl.color (yolk_col.red * char_keep.numerical_value_in (one),
              yolk_col.green * char_keep.numerical_value_in (one),
              yolk_col.blue * char_keep.numerical_value_in (one));
    constexpr int ring = 10;
    constexpr meters_t radius = 0.017f * u::m, height = 0.011f * u::m;
    for (int i = 0; i < ring; ++i) {
      const radians_t a0 = turn * i / ring, a1 = turn * (i + 1) / ring;
      const direction_t e0 = compass (a0);
      const direction_t e1 = compass (a1);
      const position_t m0 = yolk + shift (along (e0, radius * 0.7f)) +
                            shift (along (up, height * 0.75f));
      const position_t m1 = yolk + shift (along (e1, radius * 0.7f)) +
                            shift (along (up, height * 0.75f));
      dl.normal (unit_of (e0 + up * 0.6f));
      dl.vertex (yolk + shift (along (e0, radius)));
      dl.vertex (yolk + shift (along (e1, radius)));
      dl.vertex (m1);
      dl.vertex (yolk + shift (along (e0, radius)));
      dl.vertex (m1);
      dl.vertex (m0);
      dl.normal (up);
      dl.vertex (yolk + shift (along (up, height)));
      dl.vertex (m0);
      dl.vertex (m1);
    }
  }

  void draw_nest_eggs (render::DrawList& dl,
                       std::span<const Nest> nests,
                       std::span<const NestState> states,
                       const position_t& camera,
                       const plan_extent_t& period) {
    using namespace hen_parts;
    bool open = false;
    for (std::size_t k = 0; k < nests.size () && k < states.size (); ++k) {
      // The box at the copy of the world nearest the camera.
      const direction_t& out = nests[k].out;
      const position_t box =
        nests[k].at + shift (laps_toward (nests[k].at, camera, period));
      const displacement_t seen = box - camera;
      if (states[k].eggs == 0 ||
          dot (seen, seen) > (60.0f * u::m) * (60.0f * u::m))
        continue;
      if (!open) {
        dl.state (render::DrawState ());
        dl.lit (true);
        dl.fogged (true);
        dl.begin (render::Prim::Triangles);
        open = true;
      }
      const direction_t side = quantity_cast<direction> (cross (up, out));
      for (int e = 0; e < states[k].eggs; ++e) {
        const auto s = hash (static_cast<std::uint32_t> (k) * 31u, e);
        const radians_t a =
          turn * (e / 3.0f + 0.1f * unit (s, 2).numerical_value_in (one));
        const position_t at =
          box + shift (along (side, 0.05f * libm::cos (a) * u::m)) +
          shift (along (out, 0.05f * libm::sin (a) * u::m)) +
          shift (along (up, 0.02f * u::m));
        draw_egg (dl,
                  at,
                  unit_of (side * libm::cos (a + 1.3f * u::rad) +
                           out * libm::sin (a + 1.3f * u::rad) + up * 0.15f),
                  s);
      }
    }
    if (open)
      dl.end ();
  }
}
