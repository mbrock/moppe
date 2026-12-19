#ifndef MOPPE_GAME_MAP_CLIPPING_HH
#define MOPPE_GAME_MAP_CLIPPING_HH

#include <moppe/render/curves.hh>

#include <array>
#include <cmath>

namespace moppe::game::map_ground {
  // At the draw boundary. UVs stay continuous through the world's
  // seam until a triangle is split between copies of the texture.
  struct Vertex {
    float x, y, u, v;
    static Vertex interpolate (const Vertex& a, const Vertex& b, float t) {
      return { std::lerp (a.x, b.x, t),
               std::lerp (a.y, b.y, t),
               std::lerp (a.u, b.u, t),
               std::lerp (a.v, b.v, t) };
    }
  };

  struct Face {
    std::array<Vertex, 12> p;
    int count;
    void clip (float Vertex::* axis, float plane, bool less) {
      if (count < 3)
        return;
      const auto inside = [&] (const Vertex& a) {
        return less ? a.*axis <= plane : a.*axis >= plane;
      };
      bool all = true;
      for (int i = 0; i < count; ++i)
        all = all && inside (p[i]);
      if (all)
        return;
      Face out { {}, 0 };
      auto prev = p[count - 1];
      for (int i = 0; i < count; ++i) {
        const auto& here = p[i];
        if (inside (prev) != inside (here)) {
          const auto t = (plane - prev.*axis) / (here.*axis - prev.*axis);
          out.p[out.count] = Vertex::interpolate (prev, here, t);
          out.p[out.count++].*axis = plane;
        }
        if (inside (here))
          out.p[out.count++] = here;
        prev = here;
      }
      *this = out;
    }

    void crop (const render::CurveClip& rect) {
      clip (&Vertex::x, rect.v[0], false);
      clip (&Vertex::x, rect.v[2], true);
      clip (&Vertex::y, rect.v[1], false);
      clip (&Vertex::y, rect.v[3], true);
    }
  };
}

#endif
