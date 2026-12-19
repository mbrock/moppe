#include "orchard.hh"

#include <moppe/game/camp_tube.hh>

#include <cmath>
#include <numbers>
#include <random>

namespace moppe::garden {
  namespace {
    using namespace render;
    using u::m;
    constexpr float tau = 2.f * std::numbers::pi_v<float>;
    const Vec3 up (0, 1, 0);

    Vec3 radial (float a) {
      return Vec3 (std::cos (a), 0.f, std::sin (a));
    }

    Vec3 point (const Vertex& v) {
      return { v.px, v.py, v.pz };
    }

    // One folded petal per spoke, creamy white outside, warm at the heart.
    // The stems also support the fruit later in the season.
    void spray (DrawList& b, Vec3 root, float phase, bool plum, bool berry) {
      const auto direction = radial (phase);
      const auto normal = normalized (direction + up * std::sin (phase * 2.4f));
      const auto right = cross (up, direction);
      const auto above = cross (normal, right);
      const float size = berry ? .013f : .024f;
      const auto heart = root + normal * (size * 1.65f);
      b.color (.38f, .34f, .15f);
      game::camp_parts::tube (
        b, position (root), position (heart), .0021f * m, 4);
      for (int i = 0; i < (berry ? 2 : 4); ++i) {
        const auto angle = phase + 2.4f * i;
        const auto centre =
          heart + (right * std::cos (angle) + above * std::sin (angle)) *
                    (size * (i == 0 ? 0.f : 1.68f));
        const auto n = normalized (normal + right * (.52f * std::sin (angle)));
        for (int k = 0; k < 5; ++k) {
          const auto a = angle + k * tau * .2f;
          const auto d = right * std::cos (a) + above * std::sin (a);
          const auto edge = cross (n, d) * (.44f * size);
          const auto end = centre + (d + n * .26f) * size;
          const auto shoulder = centre + (d * .71f + n * .11f) * size;
          for (float side : { -1.f, 1.f }) {
            b.normal (normalized (n + d * .26f));
            b.color (1.f, .67f, .18f);
            b.vertex (centre);
            b.color (1.f, plum ? .987f : .86f, .918f);
            b.vertex (shoulder + edge * side);
            b.vertex (end);
          }
        }
      }
    }

    void crop (DrawList& f, Vec3 root, float phase, bool plum, bool berry) {
      const auto r = berry ? .009f : plum ? .022f : .043f;
      const auto tip = root + radial (phase) * (r * .48f) - up * (r * 1.64f);
      f.begin (Prim::Triangles);
      f.color (.32f, .24f, .084f);
      game::camp_parts::tube (
        f, position (root), position (tip), .0025f * m, 4);
      f.end ();
      for (int i = 0; i < (berry ? 5 : 1); ++i) {
        const auto at =
          berry ? tip + (radial (phase + i * 2.4f) - up * (i * 1.31f)) * r
                : tip;
        const auto red = .79f + .11f * std::cos (phase);
        f.color (plum ? DisplayColor (.28f, .17f, .42f)
                 : berry
                   ? DisplayColor (.69f, .047f, .103f)
                   : DisplayColor (red, .22f + .1f * std::sin (phase), .065f));
        f.push ();
        f.translate (at);
        f.scale (1.f, plum ? 1.28f : 1.f, 1.f);
        f.sphere (r, berry ? 5 : 8, berry ? 3 : 5);
        f.pop ();
      }
    }
  }

  void draw_orchard (DrawList& blossom,
                     DrawList& fruit,
                     const Tree& tree,
                     const DrawList& leaves) {
    const bool plum = tree.kind == "plum", berry = tree.kind == "berry";
    const auto& vertices = leaves.vertices ();
    if ((!plum && !berry && tree.kind != "fruit") || vertices.size () < 3)
      return;
    std::mt19937 rng (0x4ca51u);
    blossom.state ().cull = false;
    blossom.begin (Prim::Triangles);
    // Area-limited density. Use the actual triangle's centre, away from
    // cutout corners. Tiny bushes get correspondingly fewer clusters.
    const auto count = std::clamp (
      int (meters_value (tree.east_radius) * meters_value (tree.north_radius) *
           (berry ? 88.f : 61.f)),
      28,
      330);
    for (int i = 0; i < count; ++i) {
      const auto k = 3 * (rng () % (vertices.size () / 3));
      const auto& v = vertices[k];
      const auto anchor =
        (point (v) + point (vertices[k + 1]) + point (vertices[k + 2])) / 3.f;
      const auto phase = tau * std::generate_canonical<float, 24> (rng);
      auto bend = (float (v.wind) / 255.f) * proportion[one];
      blossom.wind (bend);
      fruit.wind (bend);
      spray (blossom, anchor, phase, plum, berry);
      if (i % 3 == 0)
        crop (fruit, anchor, phase, plum, berry);
    }
    blossom.end ();
  }

  void fallen_leaves (DrawList& leaves, const Survey& site) {
    // Uneven drifts under the mapped trees, not a repeating lawn decal.
    std::mt19937 rng (0x45b24u);
    auto sample = [&] { return std::generate_canonical<float, 24> (rng); };
    constexpr DisplayColor pigments[] = { { .85f, .31f, .088f },
                                          { .66f, .42f, .13f },
                                          { .92f, .63f, .12f },
                                          { .61f, .29f, .079f },
                                          { .45f, .25f, .093f } };
    leaves.state ().cull = false;
    leaves.begin (Prim::Triangles);
    for (const auto& t : site.trees) {
      if (!t.local || t.evergreen ())
        continue;
      for (int i = 0; i < 32; ++i) {
        const auto a = sample () * tau;
        const auto r = .19f + sample () * .94f;
        const auto centre =
          plan (t.foot) +
          plan_displacement (t.east_radius * (r * std::cos (a)),
                             t.north_radius * (r * std::sin (a)));
        if (!site.parcel.contains (centre))
          continue;
        const auto count = 4 + rng () % 19;
        for (unsigned j = 0; j < count; ++j) {
          const auto d = radial (sample () * tau) * sample () * .72f;
          const auto at = centre + plan_displacement (d[0] * m, d[2] * m);
          if (!site.parcel.contains (at))
            continue;
          const auto p = position_value (site.on_ground (at, .012f * m));
          const auto size =
            (.032f + .041f * sample ()) * (t.kind == "maple" ? 1.13f : .77f);
          const auto long_axis = radial (sample () * tau) * size;
          const auto across = cross (long_axis, up) * (.38f + .27f * sample ());
          const auto ridge = p + up * (size * .14f);
          auto pigment = pigments[rng () % std::size (pigments)];
          auto shade = (.76f + .23f * sample ()) * scale_factor[one];
          leaves.color (scale_display (pigment, shade));
          for (float sign : { -1.f, 1.f }) {
            const auto corner = p + across * sign;
            leaves.normal (normalized (up + across * (sign * .26f / size)));
            leaves.vertex (p - long_axis);
            leaves.vertex (ridge);
            leaves.vertex (corner);
            leaves.vertex (corner);
            leaves.vertex (ridge);
            leaves.vertex (p + long_axis);
          }
        }
      }
    }
    leaves.end ();
  }
}
