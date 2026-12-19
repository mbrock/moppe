#include "study_layer.hh"

#include <moppe/render/grid_mesh.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  using namespace render;

  namespace {
    // All readings lie on a regular lattice, clipped to the property.
    // Absent cells (e.g. behind a wall) stay transparent. The grid for
    // terrain relief is independent of the number of readings on it.
    StudyLayer drape (Renderer& r,
                      const Survey& s,
                      meters_t pitch,
                      const auto& cells,
                      auto visible,
                      auto colour) {
      auto first = std::ranges::find_if (cells, visible);
      if (first == cells.end ())
        return {};
      auto x = x_of (first->point), z = z_of (first->point);
      auto x1 = x, z1 = z;
      for (const auto& cell : cells)
        if (visible (cell)) {
          x = std::min (x, x_of (cell.point));
          z = std::min (z, z_of (cell.point));
          x1 = std::max (x1, x_of (cell.point));
          z1 = std::max (z1, z_of (cell.point));
        }
      auto count = [=] (meters_t span) {
        return int (std::lround (scalar_value (span / pitch)));
      };
      int w = count (x1 - x) + 1, h = count (z1 - z) + 1;
      std::vector<PackedRgba8> image (std::size_t (w) * h, { 0, 0, 0, 0 });
      for (const auto& cell : cells)
        if (visible (cell)) {
          int i = count (x_of (cell.point) - x);
          int j = count (z_of (cell.point) - z);
          auto c = colour (cell);
          image[j * w + i] = { c.red, c.green, c.blue };
        }
      StudyLayer layer;
      layer.values = r.create_texture ({ w,
                                         h,
                                         TextureFormat::RGBA8,
                                         TextureFilter::Nearest,
                                         TextureWrap::Clamp },
                                       image.data ());

      // Four points define a plane, even on a steep slope. A measured
      // property follows the survey at the corners of each study cell.
      const int nx = s.local_plot () ? 1 : w;
      const int nz = s.local_plot () ? 1 : h;
      DrawState state;
      state.cull = false;
      state.raster = true;
      auto mesh =
        grid_mesh (nx + 1,
                   nz + 1,
                   state,
                   layer.values.get (),
                   [&] (Vertex& v, int i, int j) {
                     auto p = plan_position (x + (i * (w / nx) - .5f) * pitch,
                                             z + (j * (h / nz) - .5f) * pitch);
                     v.px = meters_value (x_of (p));
                     v.py = meters_value (s.level (p) + .049f * u::m);
                     v.pz = meters_value (z_of (p));
                     v.ny = 1.f;
                     v.u = float (i) / nx;
                     v.v = float (j) / nz;
                   });
      layer.ground = r.create_indexed_mesh (mesh);
      return layer;
    }
  }

  DisplayColor sun_colour (hours_t time) {
    constexpr DisplayColor ramp[] = {
      { .165f, .205f, .36f }, { .20f, .39f, .58f }, { .19f, .62f, .62f },
      { .60f, .75f, .43f },   { .96f, .82f, .31f }, { 1.f, .55f, .21f },
      { .86f, .27f, .18f }
    };
    float u = std::clamp (time.numerical_value_in (si::hour) / 2.f, 0.f, 6.f);
    int i = std::min (5, int (u));
    return mix_display (ramp[i], ramp[i + 1], (u - i) * blend_weight[one]);
  }

  DisplayColor change_colour (hours_t delta) {
    // Indigo for less light, pale stone at zero, amber for more.
    // First marks at a quarter hour so smaller losses are still visible.
    constexpr DisplayColor ramp[] = {
      { .075f, .136f, .38f }, { .13f, .38f, .69f }, { .30f, .64f, .81f },
      { .55f, .76f, .84f },   { .79f, .80f, .72f }, { .93f, .80f, .46f },
      { 1.f, .69f, .19f },    { .97f, .43f, .10f }, { .77f, .18f, .061f }
    };
    const auto h = delta.numerical_value_in (si::hour);
    auto x = std::clamp (
      4.f + std::copysign (std::sqrt (std::abs (h) * 4.f), h), 0.f, 8.f);
    int i = std::min (7, int (x));
    return mix_display (ramp[i], ramp[i + 1], (x - i) * blend_weight[one]);
  }

  DisplayColor route_colour (meters_t distance) {
    constexpr DisplayColor ramp[] = {
      { .11f, .38f, .41f }, { .20f, .57f, .54f }, { .57f, .71f, .49f },
      { .83f, .77f, .43f }, { .88f, .58f, .33f }, { .79f, .39f, .29f },
      { .57f, .26f, .32f }
    };
    auto u = std::clamp (scalar_value (distance / (10.f * u::m)), 0.f, 6.f);
    auto i = std::min (5, int (u));
    return mix_display (ramp[i], ramp[i + 1], (u - i) * blend_weight[one]);
  }

  StudyLayer
  StudyLayer::heat (Renderer& r, const Survey& s, const SunMap& map) {
    const auto colour = [&] (const Cell& cell) {
      return map.comparing ? change_colour (cell.change)
                           : sun_colour (cell.sun);
    };
    auto layer = drape (
      r, s, map.step, map.cells, [] (const Cell&) { return true; }, colour);
    if (map.beds.empty ())
      return layer;
    DrawList dl;
    dl.state ().cull = false;
    dl.lit (false);
    dl.fogged (false);
    dl.begin (Prim::Quads);
    for (const auto& b : map.beds) {
      auto surface = Proposal::measured (s, b.bed);
      surface.existing = b.measured;
      surface.width = surface.soil_width ();
      surface.depth = surface.soil_depth ();
      const auto corner = [&] (int i, int j) {
        dl.vertex (at_height (surface.point (i / 3.f - .5f, j / 3.f - .5f),
                              y_of (b.bed.soil) + .008f * u::m));
      };
      for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) {
          dl.color (colour (b.readings[i + 3 * j]));
          corner (i, j);
          corner (i, j + 1);
          corner (i + 1, j + 1);
          corner (i + 1, j);
        }
    }
    dl.end ();
    layer.soil = r.create_mesh (dl);
    return layer;
  }

  StudyLayer StudyLayer::access (Renderer& r,
                                 const Survey& s,
                                 const Access& paths,
                                 std::optional<meters_t> reach) {
    return drape (
      r,
      s,
      Access::pitch,
      paths.cells (),
      [] (const Access::Step& c) { return c.inside && !c.blocked; },
      [reach] (const Access::Step& c) {
        if (c.previous < 0)
          return isolated;
        if (reach)
          return c.distance <= *reach ? supplied : too_far;
        return route_colour (c.distance);
      });
  }
}
