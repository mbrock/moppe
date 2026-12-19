#include "plot.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  namespace {
    using namespace render;
    using u::m;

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
      const float light =
        wave + (site.parcel.contains (plan (v)) ? .065f : 0.f);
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
