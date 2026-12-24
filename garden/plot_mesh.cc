#include "plot.hh"

#include <moppe/gfx/signal.hh>
#include <moppe/render/grid_mesh.hh>
#include <moppe/shared/map_clipping.hh>
#include <moppe/shared/tiled_texture.hh>

namespace moppe::garden {
  namespace {
    using namespace render;
    using u::m;

    // Dapple over many metres. The repeated ground tile supplies detail
    // below a blade's width and the colours here break up its repeats.
    PackedRgba8 turf (plan_position_t p, bool inside, meters_t margin) {
      const auto weight = smoothstep (4.f, 52.f, meters_value (margin));
      auto patches = [p] (unsigned count) {
        auto lap = [] (meters_t d) {
          return scalar_value (d / (128 * m)) * proportion[one];
        };
        return periodic_noise (
                 lap (x_of (p)), lap (z_of (p)), count, 311u + count)
          .numerical_value_in (one);
      };
      const auto light = .27f * (patches (9) - .5f) +
                         .14f * (patches (21) - .5f) +
                         .065f * (patches (43) - .5f);
      const auto dry = patches (6);
      if (inside)
        return { .53f + light + .16f * dry,
                 .77f + light,
                 .48f + light - .12f * dry };
      const auto grain = (.43f * light + .04f * (dry - .5f)) * weight;
      return { .44f + grain, .57f + grain, .42f + grain };
    }
  }

  render::TexturePtr lawn_tile (render::Renderer& r) {
    // Use the grain of the game's grass tile, but take hue from the
    // vertex colours, wet patches and the current season.
    return game::load_tiled_tga (
      r,
      "textures/grass3.tga",
      [] (std::span<std::uint8_t> pixels, int stride) {
        for (auto i = pixels.begin (); i != pixels.end (); i += stride) {
          const auto luma = (i[0] + 2 * i[1] + i[2]) / 4;
          i[0] = i[1] = i[2] = std::min (255, 91 + luma);
        }
      });
  }

  render::IndexedMesh plot_land (const Survey& site,
                                 const render::Texture* tile,
                                 std::size_t grid,
                                 LandCover cover) {
    const auto& g = site.ground.at (grid);
    const auto inner = grid ? g.outside (site.ground[grid - 1]) : Grid::Ring {};
    const auto plane = g.plane_normal ();
    DrawState state;
    state.cull = false;
    auto mesh = grid_mesh (
      g.width,
      g.height,
      state,
      tile,
      [&] (Vertex& v, int i, int j) {
        // Continue the plane to the horizon with the outer strip of
        // triangles. Measurements, shadows and walking use the finite
        // samples and never depend on this visual margin.
        auto extend = [&] (int i, int size) {
          if (!site.planar ())
            return meters_t {};
          return (i == 0 ? -1 : i == size - 1 ? 1 : 0) * 9000.f * m;
        };
        auto extra =
          plan_displacement (extend (i, g.width), extend (j, g.height));
        const auto p = g.point (i, j) + extra;
        const auto q = plan_value (p);
        const auto normal = site.planar () ? plane : g.normal (i, j);
        const auto& n = direction_value (normal);
        v.px = q.x ();
        v.py = g.samples[i + g.width * j] +
               meters_value (plane_rise (normal, extra));
        v.pz = q.z ();
        v.nx = n[0];
        v.ny = n[1];
        v.nz = n[2];
        if (cover == LandCover::grass) {
          const auto margin =
            g.spacing * std::min ({ i, j, g.width - i - 1, g.height - j - 1 });
          v.u = q.x () / 13.f;
          v.v = q.z () / 13.f;
          v.color = turf (p, site.parcel.contains (p), margin);
        } else {
          v.u = float (i) / (g.width - 1);
          v.v = float (j) / (g.height - 1);
        }
        v.lit = v.fogged = cover != LandCover::photo;
      },
      inner);
    if (cover == LandCover::photo)
      return mesh;

    // Survey meshes have no forest height texture. Bake the missing sky
    // into the material AO channel, including the snow under the trees.
    // Only permanent trees belong here; edits still cast live shadows.
    for (const auto& tree : site.trees) {
      const auto at = plan (tree.foot);
      const auto root = std::max (.42f * m, tree.trunk_radius * 4);
      const auto spread =
        plan_displacement (std::max (root, 1.4f * tree.east_radius),
                           std::max (root, 1.4f * tree.north_radius));
      const auto [left, top, right, bottom] =
        g.cells ({ at - spread, at + spread });
      for (int j = top; j <= bottom; ++j)
        for (int i = left; i <= right; ++i) {
          const auto offset = g.point (i, j) - at;
          const auto x = scalar_value (x_of (offset) / x_of (spread));
          const auto z = scalar_value (z_of (offset) / z_of (spread));
          const auto radius = x * x + z * z;
          if (radius >= 1.f)
            continue;
          const auto collar = scalar_value (length (offset) / root);
          const auto shade = (tree.evergreen () ? .37f : .19f) *
                               (1.f - smoothstep (0.f, 1.f, radius)) +
                             .44f * (1.f - smoothstep (.1f, 1.f, collar));
          auto& v = mesh.vertices[j * g.width + i];
          v.surface = Surface::of (0.f, .94f, 0.f, 0.f);
          v.wind = std::max (v.wind, PackedRgba8::quantize (shade));
        }
    }
    return mesh;
  }

  // Clip the terrain's triangles in photograph coordinates with the game
  // map's polygon clipper. Interpolating a height from just four corners
  // would bury the picture on a ridge or float it over a hollow.
  render::IndexedMesh drape_picture (const Survey& site,
                                     const spatial::Footprint& area,
                                     opacity_t ink,
                                     const render::Texture* texture) {
    using Point = game::map_ground::Vertex;
    ParcelBounds box { area.frame.at, area.frame.at };
    for (auto point : area.corners ())
      box.include (point);
    IndexedMesh result;
    const Grid* finer = nullptr;
    for (const auto& g : site.ground) {
      const auto ring = finer ? g.outside (*finer) : Grid::Ring {};
      finer = &g;
      const auto [left, top, right, bottom] = g.cells (box);
      if (right <= left || bottom <= top)
        continue;
      auto append = [&] (const Point& p) {
        const auto at = g.limit (plan_position (p.u, p.v));
        auto& v = result.vertices.emplace_back ();
        v.px = p.u;
        v.py = meters_value (*g.sample (at)) + .008f;
        v.pz = p.v;
        v.ny = 1;
        v.u = p.x;
        v.v = p.y;
        v.color.a = PackedRgba8::quantize (ink.numerical_value_in (one));
        return std::uint32_t (result.vertices.size () - 1);
      };
      struct Corner {
        Point p;
        std::optional<std::uint32_t> index;
      };
      auto triangle = [&] (Corner& a, Corner& b, Corner& c) {
        auto inside = [] (const Point& p) {
          return p.x >= 0 && p.x <= 1 && p.y >= 0 && p.y <= 1;
        };
        if (inside (a.p) && inside (b.p) && inside (c.p)) {
          for (auto* q : { &a, &b, &c }) {
            if (!q->index)
              q->index = append (q->p);
            result.indices.push_back (*q->index);
          }
          return;
        }
        game::map_ground::Face face { { a.p, b.p, c.p }, 3 };
        face.crop (CurveClip::rect (0, 0, 1, 1));
        if (face.count < 3)
          return;
        const auto first = append (face.p[0]);
        auto last = append (face.p[1]);
        for (int i = 2; i < face.count; ++i) {
          auto next = append (face.p[i]);
          result.indices.insert (result.indices.end (), { first, last, next });
          last = next;
        }
      };
      std::vector<Corner> row (right - left + 1), prev (row.size ());
      for (int z = top; z <= bottom; ++z) {
        for (int x = left; x <= right; ++x) {
          const auto at = g.point (x, z);
          const auto d = area.frame.local (at);
          const int i = x - left;
          row[i] = { { .5f + scalar_value (x_of (d) / area.width),
                       .5f + scalar_value (z_of (d) / area.depth),
                       meters_value (x_of (at)),
                       meters_value (z_of (at)) },
                     {} };
          if (i && z != top && ring (x - 1, z - 1)) {
            triangle (prev[i - 1], row[i - 1], prev[i]);
            triangle (prev[i], row[i - 1], row[i]);
          }
        }
        prev.swap (row);
      }
      if (g.limit (box.lo) == box.lo && g.limit (box.hi) == box.hi)
        break;
    }
    DrawState state;
    state.blend = true;
    state.cull = state.depth_write = false;
    if (!result.indices.empty ())
      result.runs.push_back (
        { state, texture, 0, std::uint32_t (result.indices.size ()) });
    return result;
  }
}
