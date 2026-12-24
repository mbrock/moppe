#include <moppe/game/cairn.hh>

#include <moppe/shared/model_mesh.hh>
#include <moppe/terrain/domain.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    // A small deterministic stream, so the cairn is the same stack of
    // stones on every launch of a world.
    class CairnRandom {
    public:
      explicit CairnRandom (std::uint32_t seed) : m_state (seed | 1u) {}

      proportion_t unit () {
        m_state ^= m_state << 13;
        m_state ^= m_state >> 17;
        m_state ^= m_state << 5;
        return static_cast<float> (m_state & 0xffffffu) / 16777215.0f *
               proportion[one];
      }
      proportion_t between (proportion_t low, proportion_t high) {
        return low + (high - low) * unit ().numerical_value_in (one);
      }
      scale_factor_t factor (scale_factor_t low, scale_factor_t high) {
        return low + (high - low) * unit ().numerical_value_in (one);
      }
      meters_t between (meters_t low, meters_t high) {
        return low + (high - low) * unit ().numerical_value_in (one);
      }
      radians_t between (radians_t low, radians_t high) {
        return low + (high - low) * unit ().numerical_value_in (one);
      }

    private:
      std::uint32_t m_state;
    };

    void cairn_facet (render::DrawList& list,
                      const position_t& a,
                      const position_t& b,
                      const position_t& c,
                      const position_t& centre) {
      const auto area = cross (c - a, b - a).numerical_value_in (u::m * u::m);
      if (length2 (area) < 1e-12f)
        return;
      const direction_t normal = unit_direction (normalized (area));
      list.normal (normal);
      for (const position_t& p : { a, c, b }) {
        model_mesh::project_uv (
          list, quantity_cast<isq::displacement> (p - centre), normal);
        list.vertex (p);
      }
    }

    // Three irregular belts give the stone a broken arris between its
    // bedding plane and the glacially rounded top.
    void cairn_stone (render::DrawList& list,
                      CairnRandom& random,
                      const position_t& centre,
                      meters_t radius,
                      meters_t thickness,
                      radians_t yaw,
                      const Vec3& tilt) {
      constexpr int sides = 9;
      std::array<position_t, sides> lower, ridge, upper;
      const direction_t up =
        unit_direction (normalized (Vec3 (0, 1, 0) + tilt));
      const direction_t east = unit_direction (
        normalized (cross (direction_value (up), Vec3 (0, 0, 1))));
      const direction_t north =
        unit_direction (cross (direction_value (east), direction_value (up)));
      const proportion_t squash =
        random.between (0.75f * proportion[one], 1.0f * proportion[one]);
      const auto offset = [&] (const displacement_t& delta) {
        return centre + quantity_cast<isq::position_vector> (delta);
      };
      const auto scale = [&] (float lo, float hi) {
        return random.factor (lo * scale_factor[one], hi * scale_factor[one])
          .numerical_value_in (one);
      };
      for (int i = 0; i < sides; ++i) {
        const radians_t angle =
          yaw + 2.0f * PI * u::rad * (i + scale (-0.18f, 0.18f)) / sides;
        const displacement_t radial =
          along (east, radius * libm::cos (angle)) +
          along (north,
                 radius * libm::sin (angle) * squash.numerical_value_in (one));
        const scale_factor_t lr =
          random.factor (0.88f * scale_factor[one], 1.06f * scale_factor[one]);
        const scale_factor_t lh =
          random.factor (0.1f * scale_factor[one], 0.3f * scale_factor[one]);
        lower[i] = offset (radial * lr.numerical_value_in (one) +
                           along (up, thickness * lh.numerical_value_in (one)));
        const scale_factor_t rr =
          random.factor (0.90f * scale_factor[one], 1.06f * scale_factor[one]);
        const scale_factor_t rh =
          random.factor (0.38f * scale_factor[one], 0.57f * scale_factor[one]);
        ridge[i] = offset (radial * rr.numerical_value_in (one) +
                           along (up, thickness * rh.numerical_value_in (one)));
        const scale_factor_t ur =
          random.factor (0.7f * scale_factor[one], 0.92f * scale_factor[one]);
        const scale_factor_t uh =
          random.factor (0.66f * scale_factor[one], 0.86f * scale_factor[one]);
        upper[i] = offset (radial * ur.numerical_value_in (one) +
                           along (up, thickness * uh.numerical_value_in (one)));
      }
      const scale_factor_t top_e =
        random.factor (-0.2f * scale_factor[one], 0.2f * scale_factor[one]);
      const scale_factor_t top_n =
        random.factor (-0.2f * scale_factor[one], 0.2f * scale_factor[one]);
      const position_t top =
        offset (along (up, thickness) +
                along (east, radius * top_e.numerical_value_in (one)) +
                along (north, radius * top_n.numerical_value_in (one)));
      const position_t bottom = centre;
      for (int i = 0; i < sides; ++i) {
        const int j = (i + 1) % sides;
        cairn_facet (list, top, upper[i], upper[j], centre);
        cairn_facet (list, upper[i], ridge[i], ridge[j], centre);
        cairn_facet (list, upper[i], ridge[j], upper[j], centre);
        cairn_facet (list, ridge[i], lower[i], lower[j], centre);
        cairn_facet (list, ridge[i], lower[j], ridge[j], centre);
        cairn_facet (list, lower[i], bottom, lower[j], centre);
      }
    }

    // Weathered granite, warm in the light and some of it lichened.
    void cairn_stone_colour (render::DrawList& list, CairnRandom& random) {
      const proportion_t grey =
        random.between (0.5f * proportion[one], 0.64f * proportion[one]);
      const proportion_t lichen =
        random.unit () < 0.35f * proportion[one]
          ? random.between (0.03f * proportion[one], 0.07f * proportion[one])
          : 0.0f * proportion[one];
      list.color (DisplayColor (grey.numerical_value_in (one) * 1.04f +
                                  lichen.numerical_value_in (one) * 0.5f,
                                grey.numerical_value_in (one) +
                                  lichen.numerical_value_in (one),
                                grey.numerical_value_in (one) * 0.86f -
                                  lichen.numerical_value_in (one) * 0.5f));
    }
  }

  void build_cairn (render::DrawList& list,
                    const position_t& base,
                    const direction_t& along_way,
                    std::uint32_t seed,
                    const terrain::ElevationField& ground) {
    CairnRandom random (seed * 2654435761u + 0x9e3779b9u);
    const auto scale = [&] (float lo, float hi) {
      return random.factor (lo * scale_factor[one], hi * scale_factor[one])
        .numerical_value_in (one);
    };
    const Vec3& av = direction_value (along_way);
    const displacement_t flat_fwd = displacement (Vec3 (av[0], 0.0f, av[2]));
    const direction_t forward =
      length2 (displacement_value (flat_fwd)) > 1e-6f
        ? unit_direction (normalized (displacement_value (flat_fwd)))
        : unit_direction (Vec3 (0, 0, 1));
    const direction_t side =
      unit_direction (cross (Vec3 (0, 1, 0), direction_value (forward)));
    const auto height = [&ground] (const position_t& at) {
      return terrain::surface_elevation_value (ground (plan (at))) * u::m;
    };

    // It stands at the trail's edge, not on it.
    constexpr meters_t off_trail = 1.9f * u::m;
    constexpr meters_t sunk = 0.08f * u::m;
    position_t foot =
      base + quantity_cast<isq::position_vector> (along (side, off_trail));
    foot = at_height (plan (foot), height (foot) - sunk);

    render::DrawState solid;
    solid.cull = false;
    list.state (solid);
    list.lit (true);
    list.fogged (true);
    list.begin (render::Prim::Triangles);

    // A course of rounded stones on the ground, then a column of flatter
    // ones narrowing as it rises, each set a little off the last, the way
    // a cairn is built by hand.
    constexpr radians_t turn = 2.0f * PI * u::rad;
    meters_t course = 0.0f * u::m;
    for (int i = 0; i < 6; ++i) {
      const radians_t angle =
        2.0f * PI * (i + scale (-0.2f, 0.2f)) / 6 * u::rad;
      const meters_t out =
        i == 5 ? 0.0f * u::m : random.between (0.34f * u::m, 0.42f * u::m);
      position_t at = foot + quantity_cast<isq::position_vector> (
                               along (side, out * libm::cos (angle)) +
                               along (forward, out * libm::sin (angle)));
      at =
        at_height (plan (at), std::min (y_of (at), height (at) - 0.06f * u::m));
      const meters_t radius = random.between (0.3f * u::m, 0.4f * u::m);
      const meters_t thickness = radius * scale (0.6f, 0.85f);
      course = std::max (course, thickness);
      cairn_stone_colour (list, random);
      const radians_t stone_yaw = random.between (0.0f * u::rad, turn);
      const scale_factor_t tx =
        random.factor (-0.12f * scale_factor[one], 0.12f * scale_factor[one]);
      const scale_factor_t tz =
        random.factor (-0.12f * scale_factor[one], 0.12f * scale_factor[one]);
      cairn_stone (
        list,
        random,
        at,
        radius,
        thickness,
        stone_yaw,
        Vec3 (tx.numerical_value_in (one), 0.0f, tz.numerical_value_in (one)));
    }
    constexpr std::array<meters_t, 5> radii {
      0.5f * u::m, 0.41f * u::m, 0.35f * u::m, 0.27f * u::m, 0.19f * u::m
    };
    position_t at = foot + quantity_cast<isq::position_vector> (displacement (
                             0.0f * u::m, course * 0.8f, 0.0f * u::m));
    for (const meters_t radius : radii) {
      const meters_t thickness = radius * scale (0.42f, 0.8f);
      const scale_factor_t tx =
        random.factor (-0.1f * scale_factor[one], 0.1f * scale_factor[one]);
      const scale_factor_t tz =
        random.factor (-0.1f * scale_factor[one], 0.1f * scale_factor[one]);
      cairn_stone_colour (list, random);
      cairn_stone (
        list,
        random,
        at,
        radius,
        thickness,
        random.between (0.0f * u::rad, turn),
        Vec3 (tx.numerical_value_in (one), 0.0f, tz.numerical_value_in (one)));
      const scale_factor_t side_off =
        random.factor (-0.16f * scale_factor[one], 0.16f * scale_factor[one]);
      const scale_factor_t fwd_off =
        random.factor (-0.16f * scale_factor[one], 0.16f * scale_factor[one]);
      at += quantity_cast<isq::position_vector> (
        displacement (0.0f * u::m, thickness * 0.88f, 0.0f * u::m) +
        along (side, radius * side_off.numerical_value_in (one)) +
        along (forward, radius * fwd_off.numerical_value_in (one)));
    }

    // A few stones left lying at its foot.
    for (int i = 0; i < 4; ++i) {
      const radians_t angle = random.between (0.0f * u::rad, turn);
      const meters_t out = random.between (0.8f * u::m, 1.3f * u::m);
      position_t loose = foot + quantity_cast<isq::position_vector> (
                                  along (side, out * libm::cos (angle)) +
                                  along (forward, out * libm::sin (angle)));
      loose = at_height (plan (loose), height (loose) - 0.04f * u::m);
      const meters_t radius = random.between (0.12f * u::m, 0.24f * u::m);
      cairn_stone_colour (list, random);
      const meters_t loose_thick = radius * scale (0.45f, 0.7f);
      const radians_t loose_yaw = random.between (0.0f * u::rad, turn);
      const scale_factor_t ltx =
        random.factor (-0.15f * scale_factor[one], 0.15f * scale_factor[one]);
      const scale_factor_t ltz =
        random.factor (-0.15f * scale_factor[one], 0.15f * scale_factor[one]);
      cairn_stone (list,
                   random,
                   loose,
                   radius,
                   loose_thick,
                   loose_yaw,
                   Vec3 (ltx.numerical_value_in (one),
                         0.0f,
                         ltz.numerical_value_in (one)));
    }
    list.end ();
    list.state (render::DrawState ());
  }

  void draw_snowman (render::DrawList& dl,
                     position_t feet,
                     direction_t facing,
                     scale_factor_t size,
                     DisplayColor scarf) {
    dl.push ();
    dl.translate (feet);
    const auto f = direction_value (facing);
    dl.rotate (libm::atan2 (f[0], f[2]), 0, 1, 0);
    dl.scale (size);
    dl.lit (true);
    dl.fogged (true);
    const auto ball = [&] (meters_t x, meters_t y, meters_t z, meters_t r) {
      dl.push ();
      dl.translate (displacement (x, y, z));
      dl.sphere (r, 16, 10);
      dl.pop ();
    };
    constexpr auto m = u::m;
    dl.color (.96f, .98f, 1.f);
    ball ({}, .38f * m, {}, .49f * m);
    ball ({}, .98f * m, {}, .37f * m);
    ball ({}, 1.48f * m, {}, .29f * m);
    dl.color (.06f, .07f, .11f);
    for (int i = -1; i <= 1; ++i)
      ball ({}, (.98f + .14f * i) * m, (.37f - .03f * i * i) * m, .034f * m);
    for (int side : { -1, 1 })
      ball (.105f * side * m, 1.55f * m, .258f * m, .034f * m);
    for (int i = -2; i <= 2; ++i)
      ball (.052f * i * m,
            (1.35f + .01f * i * i) * m,
            (.26f - .003f * i * i) * m,
            .018f * m);
    dl.color (1.f, .38f, .035f);
    dl.push ();
    dl.translate (displacement (0.f * m, 1.46f * m, .26f * m));
    dl.rotate (.14f * u::rad, 1, 0, 0);
    dl.cone (.067f * m, .28f * m, 12, 1);
    dl.pop ();
    dl.color (scarf);
    dl.push ();
    dl.translate (displacement (0.f * m, 1.26f * m, 0.f * m));
    dl.scale (1.f, .31f, 1.f);
    dl.sphere (.31f * m, 20, 10);
    dl.pop ();
    dl.push ();
    dl.translate (displacement (.18f * m, 1.1f * m, .31f * m));
    dl.rotate (-.37f * u::rad, 1, 0, 0);
    dl.scale (.34f, 1.f, .14f);
    dl.cube (.39f * m);
    dl.pop ();
    for (int i = 0; i < 5; ++i)
      ball ({}, (1.68f + .046f * i) * m, {}, (.25f - .034f * i) * m);
    dl.color (1.f, .83f, .34f);
    ball ({}, 2.f * m, {}, .08f * m);
    dl.pop ();
  }

  void build_fieldstone (render::DrawList& list,
                         std::uint32_t seed,
                         const position_t& centre,
                         meters_t radius,
                         meters_t thickness,
                         radians_t yaw,
                         const Vec3& tilt) {
    CairnRandom random (seed * 2246822519u + 0x165667b1u);
    list.begin (render::Prim::Triangles);
    cairn_stone_colour (list, random);
    cairn_stone (list, random, centre, radius, thickness, yaw, tilt);
    list.end ();
  }
}
