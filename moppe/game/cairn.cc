#include <moppe/game/cairn.hh>

#include <moppe/game/model_mesh.hh>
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

      float unit () {
        m_state ^= m_state << 13;
        m_state ^= m_state >> 17;
        m_state ^= m_state << 5;
        return static_cast<float> (m_state & 0xffffffu) / 16777215.0f;
      }
      float between (float low, float high) {
        return low + (high - low) * unit ();
      }
      meters_t between (meters_t low, meters_t high) {
        return between (meters_value (low), meters_value (high)) * u::m;
      }
      radians_t between (radians_t low, radians_t high) {
        return between (radians_value (low), radians_value (high)) * u::rad;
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
        random.between (0.75f, 1.0f) * proportion[one];
      const auto offset = [&] (const displacement_t& delta) {
        return centre + quantity_cast<isq::position_vector> (delta);
      };
      for (int i = 0; i < sides; ++i) {
        const radians_t angle = yaw + 2.0f * PI * u::rad *
                                        (i + random.between (-0.18f, 0.18f)) /
                                        sides;
        const displacement_t radial =
          along (east, radius * libm::cos (angle)) +
          along (north,
                 radius * libm::sin (angle) * squash.numerical_value_in (one));
        lower[i] = offset (radial * random.between (0.88f, 1.06f) +
                           along (up, thickness * random.between (0.1f, 0.3f)));
        ridge[i] =
          offset (radial * random.between (0.90f, 1.06f) +
                  along (up, thickness * random.between (0.38f, 0.57f)));
        upper[i] =
          offset (radial * random.between (0.7f, 0.92f) +
                  along (up, thickness * random.between (0.66f, 0.86f)));
      }
      const position_t top =
        offset (along (up, thickness) +
                along (east, radius * random.between (-0.2f, 0.2f)) +
                along (north, radius * random.between (-0.2f, 0.2f)));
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
      const float grey = random.between (0.5f, 0.64f);
      const float lichen =
        random.unit () < 0.35f ? random.between (0.03f, 0.07f) : 0.0f;
      list.color (grey * 1.04f + lichen * 0.5f,
                  grey + lichen,
                  grey * 0.86f - lichen * 0.5f);
    }
  }

  void build_cairn (render::DrawList& list,
                    const position_t& base,
                    const direction_t& along,
                    std::uint32_t seed,
                    const terrain::ElevationField& ground) {
    CairnRandom random (seed * 2654435761u + 0x9e3779b9u);
    Vec3 forward = direction_value (along);
    forward[1] = 0.0f;
    forward = length2 (forward) > 1e-6f ? normalized (forward) : Vec3 (0, 0, 1);
    const Vec3 side = cross (Vec3 (0, 1, 0), forward);
    // The ground's height under a point, for the stones' floats.
    const auto height = [&ground] (const Vec3& at) {
      return terrain::surface_elevation_value (
        ground (plan_position (at[0], at[2])));
    };

    // It stands at the trail's edge, not on it.
    constexpr meters_t off_trail = 1.9f * u::m;
    constexpr meters_t sunk = 0.08f * u::m;
    Vec3 foot = position_value (base) + side * meters_value (off_trail);
    foot[1] = height (foot) - meters_value (sunk);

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
        2.0f * PI * (i + random.between (-0.2f, 0.2f)) / 6 * u::rad;
      const meters_t out =
        i == 5 ? 0.0f * u::m : random.between (0.34f * u::m, 0.42f * u::m);
      Vec3 at = foot + (side * std::cos (radians_value (angle)) +
                        forward * std::sin (radians_value (angle))) *
                         meters_value (out);
      at[1] = std::min (static_cast<float> (at[1]), height (at) - 0.06f);
      const meters_t radius = random.between (0.3f * u::m, 0.4f * u::m);
      const meters_t thickness = radius * random.between (0.6f, 0.85f);
      course = std::max (course, thickness);
      cairn_stone_colour (list, random);
      cairn_stone (list,
                   random,
                   position (at),
                   radius,
                   thickness,
                   random.between (0.0f * u::rad, turn),
                   Vec3 (random.between (-0.12f, 0.12f),
                         0.0f,
                         random.between (-0.12f, 0.12f)));
    }
    constexpr std::array<meters_t, 5> radii {
      0.5f * u::m, 0.41f * u::m, 0.35f * u::m, 0.27f * u::m, 0.19f * u::m
    };
    Vec3 at = foot + Vec3 (0, meters_value (course) * 0.8f, 0);
    for (const meters_t radius : radii) {
      const meters_t thickness = radius * random.between (0.42f, 0.8f);
      const Vec3 tilt (
        random.between (-0.1f, 0.1f), 0.0f, random.between (-0.1f, 0.1f));
      cairn_stone_colour (list, random);
      cairn_stone (list,
                   random,
                   position (at),
                   radius,
                   thickness,
                   random.between (0.0f * u::rad, turn),
                   tilt);
      const float r = meters_value (radius);
      at += Vec3 (0, meters_value (thickness) * 0.88f, 0) +
            side * (r * random.between (-0.16f, 0.16f)) +
            forward * (r * random.between (-0.16f, 0.16f));
    }

    // A few stones left lying at its foot.
    for (int i = 0; i < 4; ++i) {
      const radians_t angle = random.between (0.0f * u::rad, turn);
      Vec3 loose =
        foot + (side * std::cos (radians_value (angle)) +
                forward * std::sin (radians_value (angle))) *
                 meters_value (random.between (0.8f * u::m, 1.3f * u::m));
      loose[1] = height (loose) - 0.04f;
      const meters_t radius = random.between (0.12f * u::m, 0.24f * u::m);
      cairn_stone_colour (list, random);
      cairn_stone (list,
                   random,
                   position (loose),
                   radius,
                   radius * random.between (0.45f, 0.7f),
                   random.between (0.0f * u::rad, turn),
                   Vec3 (random.between (-0.15f, 0.15f),
                         0.0f,
                         random.between (-0.15f, 0.15f)));
    }
    list.end ();
    list.state (render::DrawState ());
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
