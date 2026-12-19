#include "access.hh"
#include "existing.hh"
#include "person.hh"
#include "plot.hh"
#include "projects.hh"
#include "rain.hh"
#include "schedule.hh"
#include "test_project.hh"
#include "yard.hh"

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
      auto before = with_existing (site, features, layouts.list (site));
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

    MOPPE_TEST (existing_bed_keeps_its_soil_and_one_crop_per_layout) {
      ScratchLayouts root;
      auto bare = PlotForm { .slope_x = "2" }.create (root.directory);
      auto box = Proposal::make (Kind::bed, plan_position (9, 15));
      box.angle = 40.f * u::deg;
      box.label = "Back step";
      Plan features { { box } };
      features.save (bare, existing_file (bare));
      auto site = Survey::load (bare.directory);
      Shade world;
      prepare_site (site, world);
      MOPPE_CHECK (world.beds ().size () == 1);
      MOPPE_CHECK (!site.clear (box.at, .35f * m));
      MOPPE_CHECK (!Plan {}.accepts (site, box));
      auto fixed = world.bed_at (box.at);
      MOPPE_CHECK (fixed && fixed->angle == box.angle);
      auto planting = Proposal::measured (site, *fixed);
      MOPPE_CHECK (planting.soil_area () == box.soil_area ());
      MOPPE_CHECK (sensor_at (site, world, box.at, {}) ==
                   box.top_sensor (site));
      auto above = site.on_ground (box.at, 2 * m);
      auto down = unit_direction (Vec3 (0, -1, 0));
      MOPPE_CHECK (world.pick (above, down, { .proposed = false }).kind ==
                   Block::structure);
      auto design = site.directory.parent_path () / "design.garden";
      Layouts layouts (design);
      Plan crop;
      planting.crop = Crop::carrots;
      planting.mulch = { Covering::straw, .04f * m };
      MOPPE_CHECK (crop.sow (planting) == 0);
      layouts.create (site, crop, "Spring");
      auto spring = layouts.active ();
      auto record = Plan::read (site, spring);
      MOPPE_CHECK (record == crop);
      MOPPE_CHECK (record.shadows (site).beds ().empty ());
      MOPPE_CHECK (record.required (Covering::straw) ==
                   box.soil_area () * planting.mulch.thickness);
      int obstacles = 0;
      visit_obstacles (site, record, [&] (const Proposal&) { ++obstacles; });
      MOPPE_CHECK (obstacles == 1);
      auto schedule = Schedule (site, world, record, {}, box.at);
      MOPPE_CHECK (schedule.rows.size () == 1 && !schedule.rows[0].fixed);
      planting.crop = Crop::greens;
      crop.sow (planting);
      layouts.create (site, crop, "Autumn");
      auto current = LocalProject::read (site.directory);
      auto other = current.duplicate (root.directory, "Twin");
      auto copy = other.directory.parent_path () / "Layouts";
      MOPPE_CHECK (Plan::read (other, copy / "Spring.garden") == record);
      MOPPE_CHECK (Plan::read (other, copy / "Autumn.garden") == crop);
      MOPPE_CHECK (Plan::read (site, design).items.empty ());
      auto cannot_load = [&] (const Survey& s, const fs::path& file) {
        try {
          Plan::read (s, file);
          return false;
        } catch (const std::runtime_error&) {
          return true;
        }
      };
      MOPPE_CHECK (cannot_load (bare, spring));
      auto twice = root.directory / "duplicate.garden";
      Plan { { planting, planting } }.save (site, twice);
      MOPPE_CHECK (cannot_load (site, twice));
      MOPPE_CHECK (new_conflict (bare, bare, record));
      auto changed = features;
      changed.items.front ().width += .5f * m;
      auto altered = bare;
      install_existing (altered, changed);
      MOPPE_CHECK (new_conflict (bare, altered, record));
      changed = features;
      changed.items.front ().label = "Next to the patio";
      with_existing (bare, changed, current.designs);
      bool rejected = false;
      try {
        with_existing (bare, {}, current.designs);
      } catch (const std::runtime_error& error) {
        rejected = std::string_view (error.what ()).contains ("Autumn");
      }
      MOPPE_CHECK (rejected);
      planting.mulch = {};
      planting.crop = Crop::soil;
      crop.sow (planting);
      MOPPE_CHECK (crop.items.empty ());
      MOPPE_CHECK (!new_conflict (bare, bare, crop));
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
          with_existing (bare, p, layouts.list (bare));
          return true;
        } catch (const std::exception&) {
          return false;
        }
      };
      MOPPE_CHECK (accepts ({ { bed } }));
      auto planted = bed;
      planted.crop = Crop::greens;
      MOPPE_CHECK (!accepts ({ { planted } }));
      MOPPE_CHECK (!accepts ({ { blocked } }));
      MOPPE_CHECK (!accepts ({ { shed, shed } }));
      MOPPE_CHECK (accepts ({ { shed } }));
      auto with_shed = with_existing (bare, { { shed } }, layouts.list (bare));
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
