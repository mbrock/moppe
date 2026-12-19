#include "plot.hh"

#include <moppe/game/tiled_texture.hh>
#include <moppe/gfx/signal.hh>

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
                                 const render::Texture* tile) {
    const auto& g = site.ground.front ();
    auto n = direction_value (g.plane_normal ());
    IndexedMesh mesh;
    mesh.vertices.reserve (g.samples.size ());
    mesh.indices.reserve (6 * (g.width - 1) * (g.height - 1));
    for (int j = 0; j < g.height; ++j)
      for (int i = 0; i < g.width; ++i) {
        // Continue the plane to the horizon with the outer strip of
        // triangles. Measurements, shadows and walking use the finite
        // samples and never depend on this visual margin.
        auto extend = [] (int i, int size) {
          return (i == 0 ? -1 : i == size - 1 ? 1 : 0) * 9000.f * m;
        };
        auto extra =
          plan_displacement (extend (i, g.width), extend (j, g.height));
        const auto p = g.point (i, j) + extra;
        const auto q = plan_value (p);
        const auto margin =
          g.spacing * std::min ({ i, j, g.width - i - 1, g.height - j - 1 });
        const auto k = std::uint32_t (mesh.vertices.size ());
        auto& v = mesh.vertices.emplace_back ();
        v.px = q.x ();
        v.py =
          g.samples[k] -
          meters_value ((x_of (extra) * n[0] + z_of (extra) * n[2]) / n[1]);
        v.pz = q.z ();
        v.nx = n[0];
        v.ny = n[1];
        v.nz = n[2];
        v.u = q.x () / 13.f;
        v.v = q.z () / 13.f;
        v.color = turf (p, site.parcel.contains (p), margin);
        v.lit = v.fogged = 1;
        if (i && j) {
          const auto a = k - g.width;
          mesh.indices.insert (mesh.indices.end (),
                               { a - 1, k - 1, a, a, k - 1, k });
        }
      }
    DrawState state;
    state.cull = false;
    mesh.runs.push_back (
      { state, tile, 0, std::uint32_t (mesh.indices.size ()) });
    return mesh;
  }
}
