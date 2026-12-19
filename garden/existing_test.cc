#include "access.hh"
#include "existing.hh"
#include "person.hh"
#include "plot.hh"
#include "projects.hh"
#include "rain.hh"
#include "test_project.hh"

#include <tests/test.hh>

#include <fstream>

namespace moppe::garden {
  namespace {
    using u::m;
    MOPPE_TEST (local_plot_keep_existing_features_across_new_layouts) {
      ScratchLayouts root;
      auto site = PlotForm {}.create (root.directory);
      const auto design = site.directory.parent_path () / "design.garden";
      Layouts layouts (design);
      auto house = Proposal::make (Kind::house, plan_position (9, 7));
      house.angle = 12.f * u::deg;
      house.label = "Cottage";
      auto spruce = Proposal::make (Kind::spruce, plan_position (20, 6));
      auto patio = Proposal::make (Kind::patio, plan_position (5, 16));
      auto bench = Proposal::make (Kind::bench, patio.at);
      auto rail = Proposal::make (Kind::fence, plan_position (17, 12));
      const Plan features { { house, spruce, patio, bench, rail } };
      auto before = with_existing (site, features, layouts);
      MOPPE_CHECK (!fs::exists (existing_file (site)));
      MOPPE_CHECK (!fs::exists (design));
      MOPPE_CHECK (site.buildings.empty () && site.trees.empty ());
      features.save (site, existing_file (site));
      auto loaded = Survey::load (site.directory);
      MOPPE_CHECK (loaded.buildings.size () == 1);
      MOPPE_CHECK (loaded.trees.size () == 1 && loaded.trees[0].evergreen ());
      MOPPE_CHECK (loaded.hardscape.size () == 3);
      MOPPE_CHECK (loaded.fixed_surfaces ().size () ==
                   before.fixed_surfaces ().size ());
      MOPPE_CHECK (loaded.marks[0].name == "Cottage");
      MOPPE_CHECK (loaded.clear (plan_position (4, 15), .3f * m));
      for (auto v : { house.at, spruce.at, rail.at, bench.at })
        MOPPE_CHECK (!loaded.clear (v, .3f * m));
      auto path = Proposal::make (Kind::path, plan_position (4, 15));
      MOPPE_CHECK (path.on_clear_ground (loaded));
      MOPPE_CHECK (!house.on_clear_ground (loaded));
      auto bed = Proposal::make (Kind::bed, path.at);
      MOPPE_CHECK (!bed.on_clear_ground (loaded));
      MOPPE_CHECK (layouts.start (loaded).items.empty ());
      layouts.create (loaded, { { path } }, "Summer");
      layouts.create (loaded, {}, "Autumn");
      MOPPE_CHECK (layouts.list (loaded).size () == 3);
      MOPPE_CHECK (layouts.swap (loaded).items[0] == path);
      auto base = read_plot (site.directory);
      auto editable = Plan::read (base, existing_file (site));
      MOPPE_CHECK (editable.items == features.items);
      MOPPE_CHECK (base.trees.empty () && base.buildings.empty ());
      MOPPE_CHECK (base.hardscape.empty ());
      Access routes;
      routes.layout (loaded, {});
      MOPPE_CHECK (routes.measure (loaded.spawn ()));
      MOPPE_CHECK (routes.to (path.at).has_value ());
      bool centre = false;
      for (const auto& cell : routes.cells ())
        if (cell.inside && length (plan (cell.point) - rail.at) < .20f * m) {
          MOPPE_CHECK (cell.blocked);
          centre = true;
        }
      MOPPE_CHECK (centre);
      Gardener g (loaded);
      g.load (plan_position (17, 13.4f), {}, {});
      for (int i = 0; i < 60; ++i)
        g.advance ((1.f / 30) * u::s, { .forward = 1 });
      MOPPE_CHECK (z_of (plan (g.feet ())) > 12.f * m);
    }

    MOPPE_TEST (local_plot_existing_edit_protects_the_start_and_all_layouts) {
      ScratchLayouts root;
      auto bare = PlotForm {}.create (root.directory);
      Layouts layouts (bare.directory.parent_path () / "design.garden");
      auto bed = Proposal::make (Kind::bed, plan_position (6, 15));
      auto shed = Proposal::make (Kind::shed, bed.at);
      auto blocked = Proposal::make (Kind::bench, bare.spawn ());
      auto accepts = [&] (Plan p) {
        try {
          with_existing (bare, p, layouts);
          return true;
        } catch (const std::exception&) {
          return false;
        }
      };
      MOPPE_CHECK (!accepts ({ { bed } }));
      MOPPE_CHECK (!accepts ({ { blocked } }));
      MOPPE_CHECK (!accepts ({ { shed, shed } }));
      MOPPE_CHECK (accepts ({ { shed } }));
      auto with_shed = with_existing (bare, { { shed } }, layouts);
      layouts.history ().remember ({});
      layouts.history ().remember ({ { bed } });
      layouts.discard_if ([&] (const Plan& p) {
        return new_conflict (bare, with_shed, p) != nullptr;
      });
      Plan undo;
      MOPPE_CHECK (layouts.history ().undo (undo) && undo.items.empty ());
      MOPPE_CHECK (!layouts.history ().can_undo ());
      layouts.create (bare, { { bed } }, "Kitchen garden");
      layouts.create (bare, {}, "Spring");
      MOPPE_CHECK (!accepts ({ { shed } }));
      shed.at = plan_position (18, 7);
      MOPPE_CHECK (accepts ({ { shed } }));
      MOPPE_CHECK (!fs::exists (existing_file (bare)));
      MOPPE_CHECK (layouts.swap (bare).items[0] == bed);
    }
  }
}
