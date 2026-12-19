#include <moppe/game/map_sheet.hh>

#include <moppe/shared/map_clipping.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace map_ground {
    using namespace mp_units;

    // Keep an extra border for panning and snap the lattice to the
    // country. Rolling the patch doesn't move previously sampled ridges.
    constexpr int half = MapRelief::side / 2;
  }

  void MapReliefCache::update (const map::SurfaceGeometry& surface,
                               const terrain::WaterView& water,
                               meters_t sea,
                               plan_position_t target,
                               meters_t footprint,
                               plan_extent_t period) {
    using namespace map_ground;
    if (patch && patch->period == period) {
      const auto d = terrain::torus_offset (patch->center, target, period);
      const auto extent = half * patch->cell;
      if (footprint < .83f * extent && footprint > .42f * extent &&
          std::max (abs (x_of (d)), abs (z_of (d))) < extent - footprint)
        return;
    }
    const auto fresh = std::make_shared<MapRelief> ();
    fresh->period = period;
    const auto raw = std::max (1.f, meters_value (footprint) / (half * .77f));
    fresh->cell = std::exp2 (.5f * std::ceil (2.f * std::log2 (raw))) * u::m;
    const auto snap = [&] (meters_t a) {
      return std::round (scalar_value (a / fresh->cell)) * fresh->cell;
    };
    fresh->center = plan_position (snap (x_of (target)), snap (z_of (target)));
    for (int j = 0; j < MapRelief::side; ++j)
      for (int i = 0; i < MapRelief::side; ++i) {
        const auto p =
          fresh->center + plan_displacement ((i - half) * fresh->cell,
                                             (j - half) * fresh->cell);
        const auto at = at_height (p, meters_t {});
        auto level = spatial::sample<terrain::surface_elevation> (surface, at);
        if (water)
          level =
            std::max (level, water.sample<terrain::surface_elevation> (at));
        fresh->heights[j * MapRelief::side + i] =
          std::max (sea, terrain::surface_elevation_value (level) * u::m);
      }
    patch = fresh;
  }

  namespace map_ground {
    struct GroundMesh {
      render::DrawList& dl;
      const render::CurveClip& rect;
      bool local;
      void triangle (const Vertex& a, const Vertex& b, const Vertex& c) {
        const auto x0 = std::min ({ a.x, b.x, c.x });
        const auto x1 = std::max ({ a.x, b.x, c.x });
        const auto y0 = std::min ({ a.y, b.y, c.y });
        const auto y1 = std::max ({ a.y, b.y, c.y });
        if (x1 <= rect.v[0] || x0 >= rect.v[2] || y1 <= rect.v[1] ||
            y0 >= rect.v[3])
          return;
        const auto u0 = local ? 0.f : std::floor (std::min ({ a.u, b.u, c.u }));
        const auto u1 = local ? 1.f : std::max ({ a.u, b.u, c.u });
        const auto v0 = local ? 0.f : std::floor (std::min ({ a.v, b.v, c.v }));
        const auto v1 = local ? 1.f : std::max ({ a.v, b.v, c.v });
        const bool inside = x0 >= rect.v[0] && x1 <= rect.v[2] &&
                            y0 >= rect.v[1] && y1 <= rect.v[3];
        for (auto v = v0; v < v1; v += 1.f)
          for (auto u = u0; u < u1; u += 1.f) {
            const auto emit = [&] (Vertex p) {
              dl.uv (p.u - u, p.v - v);
              dl.vertex (p.x, p.y);
            };
            if (inside && u1 <= u0 + 1.f && v1 <= v0 + 1.f) {
              emit (a);
              emit (b);
              emit (c);
              return;
            }
            Face f { { a, b, c }, 3 };
            if (!inside)
              f.crop (rect);
            if (u1 > u0 + 1.f) {
              f.clip (&Vertex::u, u, false);
              f.clip (&Vertex::u, u + 1.f, true);
            }
            if (v1 > v0 + 1.f) {
              f.clip (&Vertex::v, v, false);
              f.clip (&Vertex::v, v + 1.f, true);
            }
            for (int i = 2; i < f.count; ++i) {
              emit (f.p[0]);
              emit (f.p[i - 1]);
              emit (f.p[i]);
            }
          }
      }
    };
  }

  void MapSheet::draw_ground (render::DrawList& dl,
                              const MapViewTransform& view) const {
    using namespace map_ground;
    if (!m_texture || view.clip.v[3] < 0.f ||
        view.scale <= decltype (view.scale) {})
      return;
    const auto& r = view.clip.v;
    const auto d =
      terrain::torus_offset (m_local_center, view.center, view.period);
    const auto local =
      m_local_texture && !view.whole_world &&
      std::max (abs (x_of (d)), abs (z_of (d))) + view.reach () <=
        .5f * m_local_span;
    const auto w = local ? m_local_span : x_of (view.period);
    const auto h = local ? m_local_span : z_of (view.period);
    if (w <= meters_t {} || h <= meters_t {})
      return;
    const auto cu = local ? .5f + scalar_value (x_of (d) / w)
                          : scalar_value (x_of (view.center) / w);
    const auto cv = local ? .5f + scalar_value (z_of (d) / h)
                          : scalar_value (z_of (view.center) / h);
    const auto pitched = view.focus > meters_t {};
    // Project the plane first to allocate more triangles close to
    // the eye. Bound the lattice by the frustum through both extremes
    // of relief. Then raise each vertex to its actual survey level.
    const auto height =
      points_value (view.span_x * view.scale) * scalar_value (view.rise);
    const auto extra = pitched ? height * .21f + 1.f : 0.f;
    const auto width = r[2] - r[0], depth = r[3] - r[1];
    const auto cols = pitched ? std::clamp (int (width / 11.f), 14, 54) : 1;
    const auto rows = pitched ? std::clamp (int (depth / 10.f), 14, 60) : 1;
    GroundMesh mesh { dl, view.clip, local };
    std::array<Vertex, 55> prev {}, row {};
    dl.color (1.f, 1.f, 1.f, opacity_value (view.alpha));
    dl.set_texture (local ? m_local_texture.get () : m_texture.get ());
    dl.begin (render::Prim::Triangles);
    for (int j = 0; j <= rows; ++j) {
      const auto y = std::lerp (r[1] - extra, r[3] + extra, float (j) / rows);
      for (int i = 0; i <= cols; ++i) {
        const auto x = std::lerp (r[0] - extra, r[2] + extra, float (i) / cols);
        const auto delta = view.offset_at (x * u::pt, y * u::pt, {});
        const auto p = view.project (x_of (delta), z_of (delta));
        row[i] = { points_value (p.x),
                   points_value (p.y),
                   cu + scalar_value (x_of (delta) / w),
                   cv + scalar_value (z_of (delta) / h) };
        if (i && j) {
          mesh.triangle (prev[i - 1], prev[i], row[i]);
          mesh.triangle (prev[i - 1], row[i], row[i - 1]);
        }
      }
      prev.swap (row);
    }
    dl.end ();
    dl.set_texture (nullptr);
  }
}
