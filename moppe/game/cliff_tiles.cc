#include <moppe/game/cliff_tiles.hh>

#include <moppe/game/generated_world.hh>
#include <moppe/game/places.hh>
#include <moppe/render/surface_detail.hh>
#include <moppe/terrain/biomes.hh>
#include <moppe/terrain/dual_contour.hh>

#include <algorithm>
#include <cmath>
#include <set>

namespace moppe::game {
  namespace cliff {
    constexpr auto m = u::m;
    // Eight fine cells. The heightfield remains the floor under an overhang;
    // a cut can remove projecting rock, never the floor the rider stands on.
    struct Patch {
      meters_t cell, sea;
      std::array<std::array<meters_t, 9>, 9> heights {};
      plan_direction_t uphill = plan_unit_direction (Vec2 (0, 1));
      bool chalk = false, stack = false, blasted = false;
      radians_t phase {};

      meters_t ground (meters_t x, meters_t z) const {
        const auto index = [&] (meters_t d) {
          return std::clamp (
            4.f + (d / cell).numerical_value_in (one), 0.f, 8.f);
        };
        const auto u = index (x), v = index (z);
        const int i = std::min (7, int (u)), j = std::min (7, int (v));
        const auto row = [&] (int k) {
          return heights[k][i] + (heights[k][i + 1] - heights[k][i]) * (u - i);
        };
        return row (j) + (row (j + 1) - row (j)) * (v - j);
      }

      meters_t operator() (displacement_t p) const {
        const auto x = x_of (p), z = z_of (p), y = y_of (p);
        const auto back = ground (x, z);
        const auto edge = 4.f * cell - std::max (abs (x), abs (z));
        const auto skin = y - back + std::min (edge, .65f * m);
        if (skin < -1.f * m || edge < meters_t {})
          return skin;
        const auto axis = uphill.numerical_value_in (one);
        const auto across = x * axis[1] - z * axis[0];
        const auto into = x * axis[0] + z * axis[1];
        if (abs (across) > 18.f * m || into < -14.f * m)
          return skin;
        const auto a = meters_value (across), b = meters_value (y);
        const auto joint = (.74f * a + .065f * b) * u::rad + phase;
        const auto layer =
          (1.25f * b - .14f * a + .25f * moppe::sin (joint)) * u::rad;
        const auto flute =
          moppe::sin (joint + .19f * moppe::cos (layer) * u::rad);
        const auto relief =
          (.97f * flute + .36f * std::abs (moppe::sin (1.8f * joint)) +
           .24f * moppe::sin (layer) +
           .08f * moppe::cos (2.2f * joint + layer)) *
          m;
        const auto tide = y - sea;
        const auto lip = (1.3f + .49f * moppe::sin (joint) - .1f * a) * m;
        meters_t rock;
        if (stack) {
          const auto foot = std::max (abs (across), .8f * abs (into)) +
                            .32f * std::min (abs (across), abs (into));
          rock =
            std::max (foot - 5.6f * m + relief + .14f * tide +
                        std::max (meters_t {}, 1.7f * m - abs (tide - lip)),
                      tide - 18.f * m + .48f * across - .22f * into + relief);
        } else {
          const auto shoulder = (.00038f * a * a * a * a) * m;
          const auto rise = chalk ? tide : y;
          auto face = relief + shoulder - into +
                      ((chalk ? .021f : .055f) * meters_value (rise)) * rise;
          if (chalk) {
            const auto cut =
              length (plan_displacement (across, 1.74f * (tide - lip)));
            face += 1.16f * std::max (meters_t {}, 7.f * m - cut) - 10.f * m;
          } else if (blasted) {
            // A drill bench, set back another metre at each lift.
            face += (1.25f * std::floor (b / 3.6f) - 3.f) * m;
          } else
            face -= 3.5f * m;
          rock = std::max (face, rise - (chalk ? 21.f : 9.f) * m - .32f * into);
        }
        // Join to a shallow buried skin. It rises to the exact sampled
        // border; no free-standing vertical side caps at a tile boundary.
        const auto apron = std::max (meters_t {}, edge - .6f * m);
        const auto taper = std::clamp (meters_value (apron) * .11f, 0.f, 1.f);
        return std::min (skin,
                         std::max (rock, y - back - 2.2f * taper * apron));
      }
    };

    struct Build {
      Patch patch;
      terrain::ContourMesh mesh;
    };

    render::MeshPtr materialize (render::Renderer& renderer,
                                 const Patch& patch,
                                 terrain::ContourMesh& mesh) {
      std::vector<meters_t> clearance;
      clearance.reserve (mesh.vertices.size ());
      for (auto& p : mesh.vertices) {
        const auto limit = 4.f * patch.cell;
        auto x = x_of (p), z = z_of (p);
        if (std::max (abs (x), abs (z)) >= limit - .125f * patch.cell) {
          if (abs (x) >= limit - .125f * patch.cell)
            x = x < meters_t {} ? -limit : limit;
          if (abs (z) >= limit - .125f * patch.cell)
            z = z < meters_t {} ? -limit : limit;
          p = displacement (x, patch.ground (x, z), z);
        }
        clearance.push_back (y_of (p) - patch.ground (x, z));
      }
      std::size_t count = 0;
      std::vector<direction_t> sums (mesh.vertices.size ());
      std::vector<direction_t> faces;
      for (std::size_t i = 0; i < mesh.indices.size (); i += 3) {
        const auto a = mesh.indices[i], b = mesh.indices[i + 1],
                   c = mesh.indices[i + 2];
        if (std::max ({ clearance[a], clearance[b], clearance[c] }) <=
            meters_t {})
          continue;
        const auto& p = mesh.vertices[a];
        const auto cross_product =
          cross (displacement_value (mesh.vertices[b] - p),
                 displacement_value (mesh.vertices[c] - p));
        if (dot (cross_product, cross_product) < 1.e-9f)
          continue;
        faces.push_back (unit_direction (normalized (cross_product)));
        for (auto index : { a, b, c }) {
          mesh.indices[count++] = index;
          sums[index] += faces.back ();
        }
      }
      mesh.indices.resize (count);
      if (!count)
        return {};
      using Finish = render::SurfaceDetail;
      const auto* pores = render::structural_detail (renderer);
      const auto period = render::surface_period (Finish::Concrete);
      render::DrawList stone;
      stone.lit (true);
      stone.fogged (true);
      stone.set_texture (pores);
      stone.surface_detail (pores ? Finish::Concrete : Finish::Solid);
      stone.material (0, .86f, 0);
      stone.begin (render::Prim::Triangles);
      for (std::size_t i = 0; i < count; ++i) {
        const auto index = mesh.indices[i];
        const auto& p = mesh.vertices[index];
        const auto face = direction_value (faces[i / 3]);
        const auto sum = direction_value (sums[index]);
        const auto smooth = dot (sum, sum) > 1.e-9f ? normalized (sum) : face;
        // Keep the broken edges of a bed sharp, not its triangulation.
        const auto n = dot (smooth, face) > .25f ? smooth : face;
        const auto level = y_of (p) - .084f * x_of (p) + .045f * z_of (p);
        const auto layer = 1.68f * meters_value (level) * u::rad;
        const auto exposed =
          std::clamp (meters_value (clearance[index]) * .17f, 0.f, 1.f);
        const auto shale = .34f + .028f * libm::cos (.53f * layer);
        const auto shade =
          .027f * libm::sin (layer) + .08f * std::min (0.f, n[1]) -
          .14f *
            std::clamp (1.f - meters_value (y_of (p) - patch.sea), 0.f, 1.f);
        const auto value = shale +
                           (patch.chalk     ? .16f
                            : patch.blasted ? .075f
                                            : .023f) *
                             exposed +
                           shade;
        stone.color (value, value * .94f, value * (.86f + .03f * exposed));
        stone.normal (n);
        stone.uv (scalar_value ((x_of (p) + .67f * z_of (p)) / period),
                  scalar_value ((level + .29f * z_of (p)) / period));
        stone.vertex (p);
      }
      stone.end ();
      return renderer.create_mesh (stone);
    }
  }

  void CliffTiles::stream (render::Renderer& renderer,
                           mov::TrunkField& obstacles,
                           const GeneratedWorld& world,
                           const PlacesPlan& places,
                           const terrain::FineTerrainCache& cache,
                           position_t eye,
                           position_t rider,
                           FrameWorkers::Batch& batch,
                           bool prime) {
    using namespace cliff;
    const auto& grid = world.surface ().domain ();
    if (!cache.active () || grid.spacing_x () != grid.spacing_z ())
      return;
    // The preceding frame joined its workers. Publish both copies at once,
    // before the next shadow pass. A cut needs the new tiles in this frame.
    const auto publish = [&] {
      for (auto& [key, tile] : m_tiles)
        if (auto build = std::exchange (tile.pending, {})) {
          auto& mesh = build->mesh;
          tile.mesh = materialize (renderer, build->patch, mesh);
          if (tile.mesh)
            obstacles.set_tile_rock (
              key, tile.origin, mesh.vertices, mesh.indices);
        }
    };
    publish ();
    auto cell =
      grid.spacing_x () / float (terrain::FineTerrainSnapshot::factor);
    // Keep 3D work at the scale of a headland even on the small worlds.
    // Decimate by powers of two so both ends still land on fine samples.
    int columns = int (grid.width () / 2), rows = int (grid.height () / 2);
    while (cell < 3.f * m && columns % 2 == 0 && rows % 2 == 0 &&
           std::min (columns, rows) >= 16) {
      cell *= 2;
      columns /= 2;
      rows /= 2;
    }
    const auto width = 8.f * cell;
    m_period = plan_extent (grid.period_x (), grid.period_z ());
    const auto index = [&] (meters_t d) {
      return int (std::round ((d / width).numerical_value_in (one)));
    };
    const auto camera = terrain::wrap (plan (eye), m_period);
    const auto player = terrain::wrap (plan (rider), m_period);
    const std::array focus { index (x_of (camera)),
                             index (z_of (camera)),
                             index (x_of (player)),
                             index (z_of (player)) };
    if (m_focus == focus && m_revision == cache.revision ())
      return;
    const auto fine = cache.snapshot ();
    if (!fine)
      return;
    m_revision = fine->revision;
    m_focus = focus;
    std::set<std::uint64_t> keep;
    for (int f : { 0, 2 }) {
      for (int j = -3; j <= 3; ++j) {
        for (int i = -3; i <= 3; ++i) {
          const int x = terrain::wrap_index (focus[f] + i, columns);
          const int z = terrain::wrap_index (focus[f + 1] + j, rows);
          const auto key = (std::uint64_t (z) << 32) | std::uint32_t (x);
          if (!keep.insert (key).second)
            continue;
          const auto at =
            plan_position (x * width + 3.f * cell, z * width - 4.f * cell);
          const auto radius = plan_displacement (4.f * cell, 4.f * cell);
          const auto signature =
            fine->height_revision (at - radius, at + radius);
          auto& tile = m_tiles[key];
          if (!signature.mask || tile.ground == signature)
            continue;
          if (tile.mesh)
            obstacles.set_tile_rock (key, {}, {}, {});
          tile = { .ground = signature, .mesh = {}, .pending = {} };
          const auto centre = fine->sample_height (at);
          if (!centre)
            continue;
          const meters_t elevation (centre->delta_from_zero ());
          tile.origin = at_height (at, elevation);
          Patch patch { cell,
                        meters_t (world.params ().water_level) - elevation };
          bool ready = true;
          for (int row = 0; row <= 8; ++row)
            for (int col = 0; col <= 8; ++col) {
              const auto site =
                at + plan_displacement ((col - 4) * cell, (row - 4) * cell);
              const auto h = fine->sample_height (site);
              if (!h) {
                ready = false;
                break;
              }
              patch.heights[row][col] =
                meters_t (h->delta_from_zero ()) - elevation;
            }
          if (!ready)
            continue;
          const auto& h = patch.heights;
          const auto slope =
            plan_displacement (h[4][6] - h[4][2], h[6][4] - h[2][4]);
          const auto rise = length (slope);
          const auto climate = terrain::climate (
            grid,
            grid.offset ({ .column = grid.width () * x / columns,
                           .row = grid.height () * z / rows }));
          patch.chalk = terrain::has_provinces (grid) &&
                        climate.chalk > .5f * proportion[one] &&
                        abs (patch.sea) < 9.f * m;
          const auto seed =
            std::uint32_t (x) * 2654435761u ^ std::uint32_t (z) * 2246822519u;
          patch.phase = (seed % 997) * .021f * u::rad;
          // Play keeps only an eight-metre shore band. Look for an actual
          // headland within two tiles, not open sea at the same depth.
          if (patch.chalk && patch.sea > .15f * m && seed % 13 == 0)
            for (int k = 0; k < 8; ++k) {
              const auto angle = k * 45.f * u::deg;
              const auto p = at + plan_displacement (76.f * m * cos (angle),
                                                     76.f * m * sin (angle));
              const auto bank = spatial::sample<terrain::surface_elevation> (
                world.surface (), at_height (p, elevation));
              if (meters_t (bank.delta_from_zero ()) >
                  elevation + patch.sea + 12.f * m) {
                patch.stack = true;
                break;
              }
            }
          if (!patch.stack && rise < (patch.chalk ? 2.5f : 4.f) * cell)
            continue;
          if (rise > .01f * m)
            patch.uphill = direction_of (slope);
          if (cleared (places, tile.origin))
            continue;
          const auto road = world.road_surface ().nearest (at);
          if (road.found) {
            if (road.bridge || road.tunnel ||
                abs (road.across) < road.half_width + road.shoulder + 5.f * m ||
                elevation < meters_t (road.centre.delta_from_zero ()) + 3.f * m)
              continue;
            patch.blasted = true;
            patch.chalk = patch.stack = false;
            const auto way = road.direction.numerical_value_in (one);
            const auto side = road.across < meters_t {} ? -1.f : 1.f;
            patch.uphill = plan_unit_direction (Vec2 (-way[1], way[0]) * side);
          }
          // A hairpin or crossing can put a different road inside the
          // footprint. Reserve its entire shoulder, including portals.
          bool blocked = false;
          for (int v = -2; v <= 2 && !blocked; ++v)
            for (int u = -2; u <= 2; ++u) {
              const auto p = at + plan_displacement (u * 5.f * m, v * 5.f * m);
              const auto lane = world.road_surface ().nearest (p);
              if (cleared (places, at_height (p, elevation)) ||
                  (lane.found &&
                   (!patch.blasted || lane.segment != road.segment) &&
                   abs (lane.across) <
                     lane.half_width + lane.shoulder + 3.6f * m)) {
                blocked = true;
                break;
              }
            }
          if (blocked)
            continue;
          tile.pending = std::make_shared<Build> (Build { patch, {} });
          batch.submit ([build = tile.pending, width] {
            const auto& patch = build->patch;
            const int n = patch.chalk ? 48 : 24;
            const auto step = width / float (n);
            const auto low = -.5f * (width + step);
            const auto bottom =
              (patch.chalk ? patch.sea : meters_t {}) - 8.f * m;
            const int layers = int (
              std::ceil ((patch.chalk ? 32.f : 22.f) / meters_value (step)));
            build->mesh =
              terrain::dual_contour (displacement (low, bottom, low),
                                     { n + 1, layers, n + 1 },
                                     step,
                                     patch);
          });
        }
      }
    }
    std::erase_if (m_tiles, [&] (const auto& entry) {
      if (keep.contains (entry.first))
        return false;
      if (entry.second.mesh)
        obstacles.set_tile_rock (entry.first, {}, {}, {});
      return true;
    });
    if (prime) {
      batch.finish ();
      publish ();
    }
  }

  void CliffTiles::draw (render::Renderer& renderer, position_t eye) const {
    for (const auto& [key, tile] : m_tiles)
      if (tile.mesh) {
        const auto base = terrain::nearest_image (tile.origin, eye, m_period);
        renderer.draw_mesh_at (*tile.mesh, { Mat4::identity (), base });
      }
  }
}
