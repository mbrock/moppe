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
