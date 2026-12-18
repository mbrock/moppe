#include "yard.hh"

#include <moppe/game/riga_model.hh>
#include <moppe/game/waterworks.hh>

#include <cmath>
#include <numbers>

namespace moppe::garden {
  namespace {
    void hammock (render::DrawList& cloth, Survey& s) {
      using namespace render;
      // The rope anchor posts are in the yard model.
      cloth.state ().cull = false;
      cloth.begin (Prim::Quads);
      const Vec3 a (2.84f, 1.49f, 1.954f), b (5.327f, 1.421f, 7.343f);
      const auto right = normalized (cross (Vec3 (0, 1, 0), b - a));
      auto point = [&] (float u, float v) {
        const float span =
          std::max (0.f, std::sin (u * std::numbers::pi_v<float>));
        return a + u * (b - a) +
               right * (.59f * v * std::sqrt (std::max (0.f, span))) +
               Vec3 (0, (-1.11f + .24f * v * v) * span, 0);
      };
      for (int i = 0; i < 32; ++i)
        for (int j = -5; j < 5; ++j) {
          auto v = point (i / 32.f, j / 5.f);
          auto w = point ((i + 1) / 32.f, j / 5.f);
          auto z = point ((i + 1) / 32.f, (j + 1) / 5.f);
          auto q = point (i / 32.f, (j + 1) / 5.f);
          cloth.color (j == -5 || j == 4 ? DisplayColor (.86f, .45f, .11f)
                                         : DisplayColor (.98f, .79f, .21f));
          cloth.normal (normalized (cross (w + z - v - q, z + q - v - w)));
          cloth.vertex (v);
          cloth.vertex (w);
          cloth.vertex (z);
          cloth.vertex (q);
        }
      cloth.end ();
      cloth.state ().cull = true;
      // The rope anchors are well above the soil. Check the whole
      // suspended fabric when walking or placing a new bed.
      for (float side : { -1.f, 1.f }) {
        auto prev = plan_position (plan (point (0, side)));
        for (int j = 1; j <= 12; ++j) {
          auto next = plan_position (plan (point (j / 12.f, side)));
          s.walls.push_back ({ prev, next });
          prev = next;
        }
      }
    }

    struct Part {
      game::model_mesh::Mesh model;
      Vec3 origin;
      bool follow = false;
      bool roof = false;
      bool passage = false;
      int leaf = -1;
    };

    using namespace game::riga_model;
#define PART(p) p, p##_origin
    const Part parts[] = {
      { PART (k_container) },
      { PART (k_toilet) },
      { PART (k_workbench) },
      { PART (k_playhouse) },
      { PART (k_platforms) },
      { PART (k_picnic) },
      { PART (k_tunnel) },
      { PART (k_beds) },
      { PART (k_second_bed) },
      { PART (k_gate), false, false, true },
      { PART (k_fences), true, false, true },
      { PART (k_hammock) },
      { PART (k_rear_beds) },
      { PART (k_sand) },
      { PART (k_branches), true },
      { PART (k_bench) },
      { PART (k_left_door), false, false, true, 0 },
      { PART (k_right_door), false, false, true, 1 },
      { PART (k_barrow), false, false, true },
      { PART (k_wheel), false, false, true },
      { PART (k_toilet_door) },
      { PART (k_slide) },
      { PART (k_container_roof), false, true },
      { PART (k_toilet_roof), false, true },
      { PART (k_tunnel_roof), false, true },
    };
#undef PART

    // Fixed sections only. The store doors and barrow have the same
    // dynamic obstacles as the playable site.
    void wall (Survey& s, const Triangle& points, float height) {
      std::array<Vec3, 3> cuts;
      int count = 0;
      auto last = points[2];
      for (auto v : points) {
        if ((last[1] > height) != (v[1] > height)) {
          const float t = (height - last[1]) / (v[1] - last[1]);
          cuts[count++] = last + (v - last) * t;
        }
        last = v;
      }
      if (count == 2 && length2 (cuts[0] - cuts[1]) > .0004f)
        s.walls.push_back (
          { plan_position (plan (cuts[0])), plan_position (plan (cuts[1])) });
    }
  }

  game::KalnaSite fittings (const Survey& site) {
    game::KalnaSite k;
    k.house.at = position (k_house_origin);
    k.fences.at = position (k_fences_origin);
    k.sheds.at = position (k_sheds_origin);
    k.gate.at = position (k_gate_origin);
    k.container.at = position (k_container_origin);
    k.toilet.at = position (k_toilet_origin);
    k.workbench.at = position (k_workbench_origin);
    k.beds.at = position (k_beds_origin);
    k.second_bed.at = position (k_second_bed_origin);
    k.rear_beds.at = position (k_rear_beds_origin);
    k.tunnel.at = position (k_tunnel_origin);
    k.hammock.at = position (k_hammock_origin);
    k.platforms.at = position (k_platforms_origin);
    k.playhouse.at = position (k_playhouse_origin);
    k.picnic.at = position (k_picnic_origin);
    k.bench.at = position (k_bench_origin);
    k.sand.at = position (k_sand_origin);
    k.branches.at = position (k_branches_origin);
    k.water = game::waterworks (k, [&] (auto p) { return site.level (p); });
    return k;
  }

  std::vector<YardPart>
  yard (Survey& site, Shade& shade, const render::Texture* materials) {
    std::vector<YardPart> result;
    site.yard = fittings (site);
    // Model axes are Blender east/north/up. The hand-built boxes and
    // their planting surfaces use the same local pivots after export.
    auto bed = [&] (Vec3 pivot,
                    float yaw,
                    float w,
                    float d,
                    float bottom,
                    float rim,
                    float south = 0.f) {
      auto centre = position (pivot + Vec3 (south * std::sin (yaw),
                                            bottom + .84f * rim,
                                            south * std::cos (yaw)));
      shade.bed ({ centre, w * u::m, d * u::m, degrees_t (-yaw * u::rad) });
    };
    bed (k_beds_origin, -.481f, 1.242f, .843f, .005f, .577f);
    bed (k_second_bed_origin, .967f, 1.205f, .809f, -.013f, .539f);
    bed (k_rear_beds_origin, -.114f, 2.023f, .521f, 0.f, .325f);
    bed (k_rear_beds_origin, -.114f, 1.697f, .587f, -.017f, .279f, 2.682f);
    for (const auto& part : parts) {
      const auto pivot = part.origin;
      const auto cover = part.leaf >= 0                   ? Cover::store
                         : part.model == k_container_roof ? Cover::store_roof
                         : part.roof                      ? Cover::roof
                                                          : Cover::fixed;
      auto mesh = game::model_mesh::prepare (part.model, nullptr, materials);
      for (auto& v : mesh.vertices) {
        v.px += pivot[0];
        v.pz += pivot[2];
        v.py += part.follow
                  ? meters_value (site.level (plan_position (v.px, v.pz)))
                  : pivot[1];
      }
      const auto& indices = mesh.indices;
      auto point = [&] (std::size_t i) {
        const auto& v = mesh.vertices[indices[i]];
        return Vec3 (v.px, v.py, v.pz);
      };
      for (const auto& run : mesh.runs) {
        if (run.state.blend || run.state.glass)
          continue;
        for (auto i = run.first; i + 2 < run.first + run.count; i += 3) {
          Triangle tri { point (i), point (i + 1), point (i + 2) };
          shade.triangle (tri, Block::structure, cover);
          if (!part.passage && !part.roof) {
            wall (site, tri, pivot[1] + .34f);
            wall (site, tri, pivot[1] + .87f);
          }
        }
      }
      if (part.leaf >= 0)
        for (auto& v : mesh.vertices) {
          v.px -= pivot[0];
          v.py -= pivot[1];
          v.pz -= pivot[2];
        }
      result.push_back ({ std::move (mesh), part.roof, part.leaf });
    }

    // The light study, cursor and renderer share the same mesh.
    render::DrawList dl;
    hammock (dl, site);
    game::draw_waterworks (
      dl, site.yard, [&] (auto p) { return site.level (p); }, materials);
    auto fixtures = render::index_mesh (dl);
    for (std::size_t i = 0; i + 2 < fixtures.indices.size (); i += 3) {
      Triangle tri;
      for (int j = 0; j < 3; ++j) {
        const auto& v = fixtures.vertices[fixtures.indices[i + j]];
        tri[j] = Vec3 (v.px, v.py, v.pz);
      }
      shade.triangle (tri, Block::structure);
    }
    result.push_back ({ std::move (fixtures) });
    const auto& w = site.yard.water;
    auto solid = [&] (const game::RigaFrame& base, int w, int d) {
      auto corner = [&] (int x, int z) {
        return plan (
          base.world (displacement (x * .0005f * u::m, {}, z * .0005f * u::m)));
      };
      auto prev = corner (-w, -d);
      for (auto v :
           { corner (w, -d), corner (w, d), corner (-w, d), corner (-w, -d) }) {
        site.walls.push_back ({ prev, v });
        prev = v;
      }
    };
    solid (w.table, 2100, 1250);
    solid (w.taps[0].base, 85, 85);
    solid (w.taps[2].base, 116, 116);
    return result;
  }
}
