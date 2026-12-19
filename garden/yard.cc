#include "yard.hh"

#include <moppe/game/riga_model.hh>
#include <moppe/game/waterworks.hh>
#include <moppe/game/yard.hh>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>

namespace moppe::garden {
  namespace {
    struct Observations {
      Shade& shade;
      Survey& site;

      void outline (const spatial::Footprint& box) {
        auto corners = box.corners ();
        auto a = corners.back ();
        for (auto b : corners) {
          site.walls.push_back ({ a, b });
          a = b;
        }
      }
    };

    void hammock (render::DrawList& cloth, Observations* study) {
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
      auto clearance = meters_t::max ();
      for (int i = 0; i < 32; ++i)
        for (int j = -5; j < 5; ++j) {
          auto v = point (i / 32.f, j / 5.f);
          auto w = point ((i + 1) / 32.f, j / 5.f);
          auto z = point ((i + 1) / 32.f, (j + 1) / 5.f);
          auto q = point (i / 32.f, (j + 1) / 5.f);
          if (study)
            for (const auto& corner : { v, w, z, q })
              clearance =
                std::min (clearance,
                          corner[1] * u::m -
                            study->site.level (plan_position (plan (corner))));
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
      if (!study)
        return;
      // The rope anchors are well above the soil. Check the whole
      // suspended fabric when walking or placing a new bed.
      for (float side : { -1.f, 1.f }) {
        auto prev = plan_position (plan (point (0, side)));
        for (int j = 1; j <= 12; ++j) {
          auto next = plan_position (plan (point (j / 12.f, side)));
          study->site.walls.emplace_back (prev, next, clearance);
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

    struct Planter {
      Bed bed;
      meters_t bottom, height, shift;
    };

    // The exported yard groups the two trellised boxes and the nearby
    // chair into one mesh. Sample the plot under each box independently.
    // Preserve the measured XY placement and the height of the boards.
    std::array<Planter, 4> planters (const Survey& site) {
      auto frame = [&] (Vec3 pivot,
                        float yaw,
                        float w,
                        float d,
                        float bottom,
                        float soil,
                        float rim,
                        float south = 0.f) {
        const auto at = plan_position (pivot[0] + south * std::sin (yaw),
                                       pivot[2] + south * std::cos (yaw));
        auto base = site.level (at);
        auto lift = (soil - bottom) * u::m;
        return Planter { { at_height (at, base + lift),
                           w * u::m,
                           d * u::m,
                           degrees_t (-yaw * u::rad) },
                         base,
                         rim * u::m,
                         base - (pivot[1] + bottom) * u::m };
      };
      return {
        frame (k_beds_origin, -.481f, 1.242f, .843f, .00488f, .489746f, .577f),
        frame (
          k_second_bed_origin, .967f, 1.205f, .809f, .00781f, .460449f, .539f),
        frame (
          k_rear_beds_origin, -.114f, 2.023f, .521f, .00049f, .273438f, .325f),
        frame (k_rear_beds_origin,
               -.114f,
               1.697f,
               .587f,
               -.01660f,
               .217773f,
               .279f,
               2.682f)
      };
    }

    void seat (render::Vertex& v,
               std::span<const Planter> frames,
               const Survey& site) {
      const auto at = plan_position (v.px, v.pz);
      for (const auto& frame : frames) {
        auto footprint = frame.bed;
        footprint.width += .28f * u::m;
        footprint.depth += .28f * u::m;
        if (!footprint.contains (at))
          continue;
        v.py += meters_value (frame.shift);
        // Keep the rim level, extending the lower edge into the ground
        // where the slope falls away from the centre of the frame.
        if (v.py < meters_value (frame.bottom) + .035f)
          v.py = std::min (v.py, meters_value (site.level (at)) - .014f);
        return;
      }
    }

    // Fixed sections only. The store doors and barrow have the same
    // dynamic obstacles as the playable site.
    void wall (Observations& study, const Triangle& points, float height) {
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
        study.site.walls.push_back (
          { plan_position (plan (cuts[0])), plan_position (plan (cuts[1])) });
    }
  }

  std::optional<Bed> surveyed_bed (const Survey& site, plan_position_t at) {
    for (const auto& item : site.hardscape)
      if (item.kind == Kind::bed && item.at == at)
        return item.bed (site);
    if (!site.source.kalna)
      return {};
    for (const auto& frame : planters (site))
      if (plan (frame.bed.soil) == at)
        return frame.bed;
    return {};
  }

  std::array<mov::SolidBox, 4> bed_solids (const Survey& site) {
    std::array<mov::SolidBox, 4> boxes;
    int i = 0;
    for (const auto& frame : planters (site)) {
      const auto& b = frame.bed;
      const auto a = radians_in (radians_t (b.angle));
      const auto x = Vec3 (std::cos (a), 0.f, std::sin (a));
      boxes[i++] = { .center = site.on_ground (plan (b.soil), frame.height / 2),
                     .x_axis = unit_direction (x),
                     .z_axis = unit_direction (Vec3 (-x[2], 0, x[0])),
                     .half_extents = spatial_extent_in_metres (
                       .5f * Vec3 (meters_value (b.width),
                                   meters_value (frame.height),
                                   meters_value (b.depth))) };
    }
    return boxes;
  }

  meters_t store_floor (const game::KalnaSite& site,
                        plan_position_t p,
                        meters_t ground) {
    using u::m;
    auto room = game::yard::room (site, game::yard::store);
    auto local = room.ground ().local (p);
    if (abs (z_of (local)) > 1.218f * m || x_of (local) < -3.03f * m ||
        x_of (local) > 3.46f * m)
      return ground;
    // Ease over the sill. The real steel floor sits above the terrain.
    auto height = y_of (room.at) + .162f * m;
    auto blend = std::clamp (
      scalar_value ((3.46f * m - x_of (local)) / (.46f * m)), 0.f, 1.f);
    return ground + (height - ground) * blend;
  }

  void load_fittings (Survey& site) {
    auto& k = site.yard;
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
    site.catchments.push_back (
      { .frame = game::yard::room (k, game::yard::store),
        .width = 6.058f * u::m,
        .depth = 2.438f * u::m,
        .eaves = 2.59f * u::m,
        .name = "Container roof" });
  }

  static YardParts assemble (const Survey& site,
                             const render::Texture* materials,
                             Observations* study) {
    YardParts result;
    auto frames = planters (site);
    if (study)
      for (const auto& frame : frames) {
        // Low rims miss the normal 34 cm high obstacle probe.
        study->shade.bed (frame.bed);
        study->outline (frame.bed.footprint ());
      }
    const bool terrace = site.places.contains ("terrace");
    const bool playhouse = site.places.contains ("playhouse");
    const bool slabs = site.places.contains ("slabs");
    for (const auto& part : parts) {
      if (terrace && (part.model == k_tunnel || part.model == k_tunnel_roof))
        continue;
      if (playhouse && (part.model == k_playhouse || part.model == k_sand ||
                        part.model == k_slide))
        continue;
      if (slabs && part.model == k_platforms)
        continue;
      const auto pivot = part.origin;
      const auto cover = part.leaf >= 0                   ? Cover::store
                         : part.model == k_container_roof ? Cover::store_roof
                         : part.roof                      ? Cover::roof
                                                          : Cover::fixed;
      auto mesh = game::model_mesh::prepare (part.model, nullptr, materials);
      // The play asset includes green rosettes in the two trellised
      // planters. In a saved layout those crops are editable. Remove the
      // green triangles from both the render and the measured occluders.
      if (part.model == k_rear_beds) {
        std::size_t next = 0;
        for (auto& run : mesh.runs) {
          const auto start = next;
          for (auto i = run.first; i + 2 < run.first + run.count; i += 3) {
            const auto& v = mesh.vertices[mesh.indices[i]];
            // The old red seat was joined to the two planters in the
            // export. Keep the saved soil and its rims at both stations.
            if (terrace && v.px + pivot[0] < 4.f)
              continue;
            const auto c = v.color;
            if (c.g > c.r && c.g > c.b)
              continue;
            for (int j = 0; j < 3; ++j)
              mesh.indices[next++] = mesh.indices[i + j];
          }
          run.first = start;
          run.count = next - start;
        }
        std::erase_if (mesh.runs, [] (const auto& r) { return !r.count; });
        mesh.indices.resize (next);
      }
      for (auto& v : mesh.vertices) {
        v.px += pivot[0];
        v.pz += pivot[2];
        v.py += part.follow
                  ? meters_value (site.level (plan_position (v.px, v.pz)))
                  : pivot[1];
        // The hoops share a straight ridge. Sink the skirt and feet
        // into the actual slope without tilting or bending the roof.
        if (part.model == k_tunnel && v.py - pivot[1] < .05f)
          v.py +=
            meters_value (site.level (plan_position (v.px, v.pz))) - pivot[1];
        if (part.model == k_beds || part.model == k_second_bed ||
            part.model == k_rear_beds) {
          // A separate pot shares the first bed's export pivot.
          const auto tub = plan_position (-.912f, 7.641f);
          if (part.model == k_beds &&
              length (plan_position (v.px, v.pz) - tub) < .57f * u::m)
            v.py += meters_value (site.level (tub)) - pivot[1];
          else
            seat (v, frames, site);
        }
      }
      const auto& indices = mesh.indices;
      auto point = [&] (std::size_t i) {
        const auto& v = mesh.vertices[indices[i]];
        return Vec3 (v.px, v.py, v.pz);
      };
      if (study)
        for (const auto& run : mesh.runs) {
          if (run.state.blend || run.state.glass)
            continue;
          for (auto i = run.first; i + 2 < run.first + run.count; i += 3) {
            Triangle tri { point (i), point (i + 1), point (i + 2) };
            study->shade.triangle (tri, Block::structure, cover);
            if (!part.passage && !part.roof) {
              wall (*study, tri, pivot[1] + .34f);
              wall (*study, tri, pivot[1] + .87f);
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
    hammock (dl, study);
    game::draw_waterworks (dl,
                           site.yard,
                           [&] (auto p) { return site.level (p); },
                           materials,
                           { .workbench = !slabs });
    auto add =
      [&] (render::IndexedMesh mesh, bool roof = false, bool textured = false) {
        if (study)
          for (std::size_t i = 0; i + 2 < mesh.indices.size (); i += 3) {
            Triangle tri;
            for (int j = 0; j < 3; ++j) {
              const auto& v = mesh.vertices[mesh.indices[i + j]];
              tri[j] = Vec3 (v.px, v.py, v.pz);
            }
            study->shade.triangle (
              tri, Block::structure, roof ? Cover::roof : Cover::fixed);
          }
        result.push_back ({ std::move (mesh), roof, -1, textured });
      };
    add (render::index_mesh (dl));
    // The survey already carries the walking surface of the terraces.
    // Their low edging casts shadows but is not a full-height wall.
    const auto edging = site.assets () / "edging.mesh";
    if (std::filesystem::exists (edging))
      add (read_mesh (edging));
    if (!site.places.empty ()) {
      add (read_mesh (site.assets () / "places.mesh"), false, true);
      auto load = [&] (const char* name, bool roof, bool cloth) {
        const auto path = site.assets () / name;
        if (!fs::exists (path))
          return;
        auto mesh = read_mesh (path);
        if (!cloth) {
          add (std::move (mesh), roof, true);
          return;
        }
        // The translucent cover follows the game's glazing convention.
        // Count its opaque frame, but let direct sun through the weave.
        auto& state = mesh.runs.front ().state;
        state.glass = state.blend = true;
        state.depth_write = false;
        for (auto& v : mesh.vertices)
          v.color.a = 187;
        result.push_back ({ std::move (mesh), roof, -1, true });
      };
      load ("places-roof.mesh", true, false);
      load ("places-cloth.mesh", false, true);
      load ("places-roof-cloth.mesh", true, true);
    }
    if (!study)
      return result;
    const auto& w = site.yard.water;
    auto solid = [&] (const game::RigaFrame& base, int w, int d) {
      auto corner = [&] (int x, int z) {
        return plan (
          base.world (displacement (x * .0005f * u::m, {}, z * .0005f * u::m)));
      };
      auto prev = corner (-w, -d);
      for (auto v :
           { corner (w, -d), corner (w, d), corner (-w, d), corner (-w, -d) }) {
        study->site.walls.push_back ({ prev, v });
        prev = v;
      }
    };
    if (!slabs)
      solid (w.table, 2100, 1250);
    solid (w.taps ()[0].base, 85, 85);
    solid (w.taps ()[2].base, 116, 116);
    return result;
  }

  YardParts yard_meshes (const Survey& site) {
    if (!site.source.kalna)
      return {};
    return assemble (site, nullptr, nullptr);
  }

  YardParts yard (Survey& site, Shade& shade, const render::Texture* detail) {
    if (!site.source.kalna)
      return {};
    site.yard.water =
      game::waterworks (site.yard, [&] (auto p) { return site.level (p); });
    Observations study { shade, site };
    return assemble (site, detail, &study);
  }

  YardParts
  prepare_site (Survey& site, Shade& shade, const render::Texture* detail) {
    shade.surroundings (site);
    auto parts = yard (site, shade, detail);
    shade.index ();
    return parts;
  }
}
