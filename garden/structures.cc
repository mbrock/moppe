#include "structures.hh"

#include "planting.hh"

#include <moppe/shared/building_render.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/wayside_model.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  using u::m;
  using namespace game::mesh_primitives;

  Building seat_building (const Survey& s, Building b) {
    // The foundation meets the slope. The slab and roof stay level.
    spatial::Footprint base { b.frame.ground (), b.width, b.depth };
    auto high = s.level (base.frame.at);
    b.bottom = high;
    for (auto corner : base.corners ()) {
      auto y = s.level (corner);
      high = std::max (high, y);
      b.bottom = std::min (b.bottom, y);
    }
    b.bottom -= .1f * m;
    b.frame.at = at_height (base.frame.at, high);
    return b;
  }

  void draw_building (render::DrawList& dl,
                      const Building& b,
                      const game::BuildingMaterials& tiles) {
    // Local X runs along the ridge and +Z looks out of the door.
    const auto x = b.width / 2, z = b.depth / 2, y = b.eaves;
    const auto low = b.bottom - y_of (b.frame.at);
    const auto f = direction_value (b.frame.forward);
    dl.push ();
    dl.translate (b.frame.at);
    dl.rotate (std::atan2 (f[0], f[2]) * u::rad, 0, 1, 0);

    constexpr DisplayColor trim { .94f, .87f, .68f };
    const auto walls = b.shed ? DisplayColor (.49f, .56f, .42f)
                              : DisplayColor (.66f, .28f, .18f);
    constexpr DisplayColor roof { .26f, .32f, .35f };
    constexpr DisplayColor glass { .17f, .30f, .34f };
    constexpr auto h = .16f * m;
    constexpr auto lip = .04f * m;
    building_box (dl, -x, h, -z, x, y, z, walls, tiles.boards.get ());
    building_box (dl,
                  -x - lip,
                  low,
                  -z - lip,
                  x + lip,
                  h,
                  z + lip,
                  { .49f, .48f, .43f },
                  tiles.aggregate.get ());

    constexpr auto over = .17f * m;
    constexpr auto thick = .11f * m;
    if (b.rise > meters_t {}) {
      dl.push ();
      dl.rotate (90.f * u::deg, Vec3 (0, 1, 0));
      emit_gable_end (dl, z, y, y + b.rise, -x, x, walls, tiles.boards.get ());
      // Reduce the overhang on a steep roof so the eave cannot cross
      // the ground. The surveyed wall still ends at exactly y.
      auto extension = std::min (over, z * scalar_value (y / b.rise) / 4);
      const auto edge = y - b.rise * scalar_value (extension / z);
      emit_gable_roof (dl,
                       z + extension,
                       -x - over,
                       x + over,
                       edge,
                       y + b.rise,
                       thick,
                       roof,
                       trim,
                       tiles.folded_sheet.get ());
      dl.pop ();
    } else {
      building_box (dl,
                    -x - over,
                    y,
                    -z - over,
                    x + over,
                    y + thick,
                    z + over,
                    roof,
                    tiles.folded_sheet.get ());
    }

    for (int end : { -1, 1 }) {
      auto detail = [&] (meters_t u,
                         meters_t v,
                         meters_t forward,
                         meters_t w,
                         meters_t height,
                         meters_t depth,
                         DisplayColor colour) {
        const auto p = (z + forward) * end;
        building_box (dl,
                      u - w / 2,
                      v - height / 2,
                      p - depth / 2,
                      u + w / 2,
                      v + height / 2,
                      p + depth / 2,
                      colour,
                      nullptr);
      };
      for (int side : { -1, 1 })
        detail (side * (x - .04f * m),
                (y + h) / 2,
                {},
                .13f * m,
                y - h,
                .1f * m,
                trim);
      if (y < 2.2f * m || x < .88f * m)
        continue;
      const int half = b.shed ? 0 : int (scalar_value (x / (2.15f * m)));
      for (int i = -half; i <= half; ++i) {
        const auto u = i * 2 * x / (2 * half + 1);
        const bool door = end > 0 && !i;
        const auto height = (door ? 1.94f : 1.18f) * m;
        const auto v = door ? h + height / 2 : 1.39f * m;
        detail (u, v, {}, 1.14f * m, height + .14f * m, .12f * m, trim);
        detail (
          u, v, .065f * m, .98f * m, height, .04f * m, door ? roof : glass);
        if (!door) {
          detail (u, v, .09f * m, .06f * m, height, .04f * m, trim);
          detail (u, v, .09f * m, 1.f * m, .06f * m, .04f * m, trim);
        }
      }
    }
    dl.pop ();
  }

  void draw_structure (render::DrawList& dl,
                       const Survey& s,
                       const Proposal& p,
                       const game::BuildingMaterials& tiles) {
    if (p.roofed ()) {
      draw_building (dl, p.building (s), tiles);
      return;
    }
    dl.push ();
    dl.translate (s.on_ground (p.at));
    dl.rotate (-radians_t (p.angle), world_up);
    if (p.kind == Kind::post)
      game::draw_hose_post (dl, nullptr);
    else if (p.kind == Kind::bench) {
      // wayside.py's bench has a raked back in -Z. Re-centre its
      // visible bounds before putting the splayed legs in the ground.
      dl.scale (scalar_value (p.width / (2.12f * m)),
                scalar_value (p.height / (1.01f * m)),
                scalar_value (p.depth / (.68f * m)));
      dl.translate (displacement ({}, {}, .08f * m));
      game::record_wayside (dl,
                            game::wayside_model::bench,
                            tiles.boards.get (),
                            tiles.aggregate.get ());
    } else if (p.kind == Kind::fence) {
      const auto profile = p.outline ().frame;
      const auto base = s.level (p.at);
      RailFence fence { .height = p.height,
                        .depth = std::min (p.depth, p.width / 2),
                        .colour = { .72f, .55f, .35f } };
      dl.material (0, .8f, 0);
      emit_fence (
        dl,
        -p.width / 2 + fence.depth / 2,
        p.width / 2 - fence.depth / 2,
        {},
        fence,
        [&] (meters_t x) { return s.level (profile.world (x, {})) - base; });
    }
    dl.pop ();
  }

  static std::vector<Triangle> triangles_of (const render::DrawList& dl) {
    const auto& vertices = dl.vertices ();
    std::vector<Triangle> triangles (vertices.size () / 3);
    for (size_t i = 0; i < vertices.size (); ++i) {
      const auto& v = vertices[i];
      triangles[i / 3][i % 3] = Vec3 (v.px, v.py, v.pz);
    }
    return triangles;
  }

  static void draw_site (render::DrawList& dl,
                         const Survey& s,
                         const game::BuildingMaterials& tiles,
                         bool include_ground = true) {
    for (const auto& item : s.hardscape) {
      if (item.structure ())
        draw_structure (dl, s, item, tiles);
      else if (include_ground)
        draw_planting (dl, s, item, nullptr);
    }
    for (const auto& building : s.buildings)
      draw_building (dl, building, tiles);
    // The registered yard already contains its actual fences and gate.
    if (s.source.kalna)
      return;
    const auto fence = Proposal::make (Kind::fence, {});
    for (auto edge : s.parcel.boundary ()) {
      auto rail = fence.stretched (edge.a, edge.b, false);
      rail.height = s.parcel.fence ().height;
      draw_structure (dl, s, rail, tiles);
    }
  }

  std::vector<Triangle> fixed_triangles (const Survey& s) {
    render::DrawList dl;
    draw_site (dl, s, {}, false);
    return triangles_of (dl);
  }

  std::vector<Triangle> structure_triangles (const Survey& s,
                                             const Proposal& p) {
    render::DrawList dl;
    draw_structure (dl, s, p);
    return triangles_of (dl);
  }

  render::IndexedMesh fixed_structures (const Survey& site,
                                        const game::BuildingMaterials& tiles) {
    render::DrawList dl;
    draw_site (dl, site, tiles);
    dl.batch_static_materials ();
    return index_mesh (dl);
  }
}
