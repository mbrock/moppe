#include "yard.hh"

#include <moppe/game/riga_model.hh>

#include <cmath>

namespace moppe::garden {
  namespace {
    struct Part {
      game::model_mesh::Mesh model;
      Vec3 origin;
      bool follow = false;
      bool roof = false;
      bool passage = false;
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
      { PART (k_left_door) },
      { PART (k_right_door) },
      { PART (k_barrow) },
      { PART (k_wheel) },
      { PART (k_toilet_door) },
      { PART (k_slide) },
      { PART (k_container_roof), false, true },
      { PART (k_toilet_roof), false, true },
      { PART (k_tunnel_roof), false, true },
    };
#undef PART

    // A waist-high section through the rigid meshes. The closed storage
    // doors are included, the greenhouse entrance is open.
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

  std::vector<YardPart>
  yard (Survey& site, Shade& shade, const render::Texture* materials) {
    std::vector<YardPart> result;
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
          shade.triangle (tri, Block::structure);
          if (!part.passage && !part.roof) {
            wall (site, tri, pivot[1] + .34f);
            wall (site, tri, pivot[1] + .87f);
          }
        }
      }
      result.push_back ({ std::move (mesh), part.roof });
    }
    return result;
  }
}
