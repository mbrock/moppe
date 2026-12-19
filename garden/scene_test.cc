#include "projects.hh"
#include "scene.hh"

#include <moppe/render/surface_detail.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>

namespace moppe::garden {
  namespace {
    struct SceneRecorder : test::RecordingRenderer {
      int textures = 0;
      render::TexturePtr create_texture (const render::TextureDesc&,
                                         const void*) override {
        ++textures;
        return std::make_shared<render::Texture> ();
      }
    };

    MOPPE_TEST (local_plot_drape_clipped_cells_without_covering_the_gaps) {
      auto s = PlotForm {}.preview ();
      struct Recorder : test::RecordingRenderer {
        int w = 0, h = 0;
        std::vector<render::PackedRgba8> cells;
        render::IndexedMesh mesh;

        render::TexturePtr create_texture (const render::TextureDesc& d,
                                           const void* p) override {
          using namespace render;
          MOPPE_CHECK (d.filter == TextureFilter::Nearest);
          MOPPE_CHECK (d.wrap == TextureWrap::Clamp);
          w = d.width;
          h = d.height;
          auto first = static_cast<const PackedRgba8*> (p);
          cells.assign (first, first + w * h);
          return std::make_shared<Texture> ();
        }
        render::MeshPtr
        create_indexed_mesh (const render::IndexedMesh& m) override {
          mesh = m;
          return std::make_shared<render::Mesh> ();
        }
      } r;
      SunMap map;
      map.step = .25f * u::m;
      map.cells = { { s.on_ground (plan_position (5.f, 4.f)) },
                    { s.on_ground (plan_position (5.25f, 4.f)) },
                    { s.on_ground (plan_position (5.f, 4.25f)) } };
      auto layer = StudyLayer::heat (r, s, map);
      MOPPE_CHECK (r.w == 2 && r.h == 2 && r.cells.size () == 4);
      MOPPE_CHECK (r.cells[0].a && r.cells[1].a && r.cells[2].a &&
                   !r.cells[3].a);
      MOPPE_CHECK (r.mesh.vertices.size () == 4);
      MOPPE_CHECK (r.mesh.indices.size () == 6);
      MOPPE_CHECK (r.mesh.runs.front ().state.raster);
      MOPPE_CHECK (r.mesh.runs.front ().texture == layer.values.get ());
      MOPPE_CHECK (r.mesh.vertices.front ().px == 4.875f);
      MOPPE_CHECK (r.mesh.vertices.back ().pz == 4.375f);
      MOPPE_CHECK (r.mesh.vertices.back ().u == 1.f);
      s.source.grids = { "plot" };
      layer = StudyLayer::heat (r, s, map);
      MOPPE_CHECK (r.mesh.vertices.size () == 9);
      MOPPE_CHECK (r.mesh.indices.size () == 24);
      MOPPE_CHECK (r.mesh.vertices[4].v == .5f);
      map.cells.clear ();
      layer = StudyLayer::heat (r, s, map);
      MOPPE_CHECK (!layer.ground && !layer.values);
    }

    MOPPE_TEST (local_plot_route_overlay_geometry_is_constant) {
      auto site = PlotForm {}.preview ();
      SceneRecorder r;
      Access a;
      Scene scene;
      scene.access (r, site, a);
      MOPPE_CHECK (!r.textures && r.baked_vertex_counts.empty ());
      a.layout (site, {});
      MOPPE_CHECK (a.cells ().size () > 1000);
      MOPPE_CHECK (a.measure (site.spawn ()));
      scene.access (r, site, a);
      MOPPE_CHECK (r.textures == 1 && r.baked_vertex_counts.size () == 1);
      MOPPE_CHECK (r.baked_vertex_counts[0] == 6);
    }

    MOPPE_TEST (local_plot_keep_unchanged_meshes) {
      auto s = PlotForm {}.preview ();
      Plan plan;
      auto add = [&] (Kind kind, int x, int z) -> Proposal& {
        return plan.items.emplace_back (
          Proposal::make (kind, plan_position (x, z)));
      };
      add (Kind::fruit, 4, 6);
      add (Kind::fruit, 10, 6);
      add (Kind::patio, 5, 15);
      add (Kind::bench, 5, 15);
      add (Kind::bed, 12, 14).crop = Crop::tomatoes;
      add (Kind::bed, 12, 18).crop = Crop::carrots;

      SceneRecorder renderer;
      Scene scene;
      View view;
      view.go (s, Mode::plan);
      view.date (s, date_from ("2026-06-21"));
      auto& vertices = renderer.baked_vertex_counts;
      auto update = [&] {
        vertices.clear ();
        scene.update (renderer, s, plan);
        scene.vegetation (renderer, s, plan, view);
        return vertices.size ();
      };
      MOPPE_CHECK (update () > plan.items.size ());
      MOPPE_CHECK (update () == 0);
      plan.items[1].label = "Favourite apple";
      MOPPE_CHECK (update () == 0);
      plan.items.erase (plan.items.begin ());
      MOPPE_CHECK (update () == 0);
      // A bench and the paving underneath can have the same centre.
      std::swap (plan.items[1], plan.items[2]);
      MOPPE_CHECK (update () == 0);
      plan.items.erase (plan.items.begin () + 2);
      MOPPE_CHECK (update () == 0);

      plan.items.back ().width += .2f * u::m;
      // The boards, soil and plants in that one bed.
      MOPPE_CHECK (update () == 3);
      view.date (s, date_from ("2026-07-21"));
      // Tomatoes ripen. Carrots already had the same growth stage.
      MOPPE_CHECK (update () == 1);
      view.date (s, date_from ("2026-08-21"));
      MOPPE_CHECK (update () == 0);
    }

    MOPPE_TEST (local_plot_leaf_texture_lifetime) {
      auto site = PlotForm {}.preview ();
      SceneRecorder renderer;
      Scene first, second;
      render::surface_detail (renderer);
      renderer.textures = 0;
      Plan plan;
      first.update (renderer, site, plan);
      MOPPE_CHECK (renderer.textures == 0);
      plan.items.push_back (Proposal::make (Kind::fruit, plan_position (4, 4)));
      first.update (renderer, site, plan);
      MOPPE_CHECK (renderer.textures == 1);
      second.update (renderer, site, plan);
      MOPPE_CHECK (renderer.textures == 1);
    }
  }
}
