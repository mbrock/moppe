#include "plot.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  namespace {
    using namespace render;
    using u::m;

    // The survey building is a closed envelope. Work in metres in its
    // own frame, with the ridge along X and the front looking down +Z.
    void house (DrawList& dl, const Building& b) {
      const auto x = meters_value (b.width) / 2;
      const auto z = meters_value (b.depth) / 2;
      const auto y = meters_value (b.eaves);
      const auto rise = meters_value (b.rise);
      const auto low = meters_value (b.bottom - y_of (b.frame.at));
      const auto f = direction_value (b.frame.forward);
      dl.push ();
      dl.translate (b.frame.at);
      dl.rotate (std::atan2 (f[0], f[2]) * u::rad, 0, 1, 0);
      constexpr DisplayColor trim { .94f, .87f, .68f };
      constexpr DisplayColor red { .66f, .28f, .18f };
      constexpr DisplayColor roof { .22f, .28f, .31f };
      constexpr DisplayColor glass { .17f, .30f, .34f };
      auto box = [&] (DisplayColor colour, Vec3 centre, Vec3 span) {
        dl.push ();
        dl.color (colour);
        dl.translate (centre);
        dl.scale (span);
        dl.cube (1.f);
        dl.pop ();
      };
      box (red, { 0, (y + low) / 2, 0 }, { 2 * x, y - low, 2 * z });
      box ({ .44f, .43f, .38f },
           { 0, (low + .22f) / 2, 0 },
           { 2 * x + .06f, .22f - low, 2 * z + .06f });
      for (float end : { -1.f, 1.f }) {
        for (float side : { -1.f, 1.f })
          box (trim, { end * x, y / 2, side * z }, { .14f, y, .14f });
        if (rise > 0) {
          dl.color (red);
          dl.begin (Prim::Triangles);
          dl.normal (Vec3 (end, 0, 0));
          dl.vertex (end * x, y, -end * z);
          dl.vertex (end * x, y + rise, 0);
          dl.vertex (end * x, y, end * z);
          dl.end ();
        }
        // Keep the outside edge of each slope at the surveyed eave.
        dl.push ();
        dl.translate (0, y + rise / 2, end * z / 2);
        dl.rotate (end * std::atan2 (rise, z) * u::rad, 1, 0, 0);
        const auto run = std::hypot (rise, z);
        box (roof, { 0, .055f, 0 }, { 2 * x + .4f, .11f, run + .24f });
        box (trim,
             { 0, .01f, end * (run / 2 + .12f) },
             { 2 * x + .42f, .18f, .05f });
        for (float u = -x; u <= x; u += .56f)
          box (roof, { u, .12f, 0 }, { .035f, .035f, run + .24f });
        dl.pop ();
        if (y < 2.2f || x < .88f)
          continue;
        const int half = int (x / 2.15f);
        for (int i = -half; i <= half; ++i) {
          const auto u = i * 2 * x / (2 * half + 1);
          bool door = end > 0 && !i;
          const auto h = door ? 2.05f : 1.18f;
          const auto mid = door ? 1.02f : 1.39f;
          box (trim, { u, mid, end * z }, { 1.14f, h + .14f, .12f });
          box (door ? roof : glass,
               { u, mid, end * (z + .065f) },
               { .98f, h, .04f });
          if (!door) {
            box (trim, { u, mid, end * (z + .09f) }, { .06f, h, .04f });
            box (trim, { u, mid, end * (z + .09f) }, { 1.f, .06f, .04f });
          }
        }
      }
      dl.pop ();
    }
  }

  render::IndexedMesh plot_buildings (const Survey& site) {
    DrawList dl;
    dl.state ().cull = false;
    for (const auto& building : site.buildings)
      house (dl, building);
    return index_mesh (dl);
  }

  render::IndexedMesh plot_land (const Survey& site) {
    const auto& g = site.ground.front ();
    auto vertex = [&] (int x, int z) {
      return at_height (g.point (x, z), g.samples[z * g.width + x] * m);
    };
    const auto a = vertex (0, 0);
    const auto normal =
      normalized (cross (displacement_value (vertex (0, 1) - a),
                         displacement_value (vertex (1, 0) - a)));
    DrawList dl;
    dl.normal (normal);
    dl.begin (Prim::Triangles);
    auto point = [&] (int i, int j) {
      const auto v = vertex (i, j);
      const float wave = .024f * std::sin (i * 3.47f + j * 1.72f) +
                         .027f * std::cos (i * .53f - j * .28f);
      const float light = wave + (site.contains (plan (v)) ? .065f : 0.f);
      dl.color (.42f + light, .55f + light, .29f + light);
      dl.vertex (v);
    };
    for (int j = 0; j + 1 < g.height; ++j)
      for (int i = 0; i + 1 < g.width; ++i) {
        point (i, j);
        point (i, j + 1);
        point (i + 1, j);
        point (i + 1, j);
        point (i, j + 1);
        point (i + 1, j + 1);
      }
    dl.end ();
    return index_mesh (dl);
  }
}
