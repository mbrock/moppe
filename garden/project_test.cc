#include "access.hh"
#include "projects.hh"
#include "test_project.hh"

#include <tests/test.hh>

#include <fstream>

namespace moppe::garden {
  namespace {
    MOPPE_TEST (local_plot_starter_layouts_work_on_the_same_property) {
      auto example = LocalProject::read (sample_site ());
      const auto& s = example.site;
      MOPPE_CHECK (s.buildings.size () == 2);
      MOPPE_CHECK (example.designs.size () == 2);
      for (auto& design : example.designs) {
        const auto& layout = *design.preview;
        Access paths;
        paths.layout (s, layout);
        MOPPE_CHECK (paths.measure (s.spawn ()));
        MOPPE_CHECK (paths.to (s.parcel.gate ()).has_value ());
        for (int i = 0; i < int (layout.items.size ()); ++i) {
          const auto& p = layout.items[i];
          if (auto why = layout.conflict (s, p, i); !why.empty ())
            throw std::runtime_error (design.title + " item " +
                                      std::to_string (i + 1) + " " +
                                      std::string (why));
          if (p.kind == Kind::bed)
            MOPPE_CHECK (paths.to (p.at, &p).has_value ());
        }
      }
    }

    MOPPE_TEST (local_plot_layout_text_round_trips_one_item_per_line) {
      ScratchLayouts root;
      auto original = LocalProject::read (sample_site ());
      const auto& s = original.site;
      auto path = root.directory / "Notes.garden";
      auto design = *original.designs.front ().preview;
      auto& p = design.items.front ();
      p.angle = 12.345678f * u::deg;
      p.label = "Mārtiņš said \"left\", then \\ right";
      design.save (s, path);
      MOPPE_CHECK (Plan::read (s, path) == design);
      std::ifstream saved (path);
      std::string header, origin, id, first, second;
      std::getline (saved, header);
      std::getline (saved, origin);
      std::getline (saved, id);
      std::getline (saved, first);
      std::getline (saved, second);
      MOPPE_CHECK (header == "GARDEN_PLAN 6");
      MOPPE_CHECK (first.starts_with ("13 10.65 10.4 1.8 "));
      auto write = [&] (const std::string& kind, const std::string& row) {
        std::ofstream (path) << kind << "\r\n"
                             << origin << "\r\n"
                             << id << "\r\n"
                             << row << "\r\n"
                             << second;
      };
      write (header, first);
      design.items.resize (2);
      MOPPE_CHECK (Plan::read (s, path) == design);
      auto rejected = [&] {
        try {
          Plan::read (s, path);
        } catch (const std::runtime_error&) {
          return true;
        }
        return false;
      };
      write ("GARDEN_PLAN 8", first);
      MOPPE_CHECK (rejected ());
      write ("GARDEN_PLAN 6x", first);
      MOPPE_CHECK (rejected ());
      write (header, first.substr (0, first.find ('"')));
      MOPPE_CHECK (rejected ());
      write (header, first + " 0");
      MOPPE_CHECK (rejected ());
    }

    MOPPE_TEST (local_plot_duplicate_has_independent_layouts) {
      ScratchLayouts root;
      auto original = LocalProject::read (sample_site ());
      auto first = original.duplicate (root.directory, "Cottage", 1);
      const auto home = first.directory.parent_path () / "design.garden";
      auto files = Layouts (home, true);
      MOPPE_CHECK (first.plot_id != original.site.plot_id);
      MOPPE_CHECK (first.name == "Cottage");
      MOPPE_CHECK (files.start (first).items ==
                   original.designs[1].preview->items);
      MOPPE_CHECK (files.swap (first).items ==
                   original.designs[0].preview->items);
      // A folder called Layouts must not pick up a sibling's plans.
      auto second = LocalProject::read (first.directory)
                      .duplicate (root.directory, "Layouts");
      auto stored = LocalProject::read (second.directory);
      MOPPE_CHECK (stored.site.plot_id != first.plot_id);
      MOPPE_CHECK (stored.features == original.features);
      MOPPE_CHECK (stored.designs.size () == 2);
      MOPPE_CHECK (stored.designs[1].preview->items ==
                   original.designs[1].preview->items);
      files.save (first, {});
      MOPPE_CHECK (Plan::read (second, stored.designs[0].file).items ==
                   original.designs[0].preview->items);
      bool rejected = false;
      try {
        Plan::read (first, stored.designs[0].file);
      } catch (const std::runtime_error&) {
        rejected = true;
      }
      MOPPE_CHECK (rejected);
      for (const auto& f : fs::recursive_directory_iterator (root.directory))
        MOPPE_CHECK (!f.path ().filename ().string ().starts_with (".moppe-"));
    }

    MOPPE_TEST (local_plot_adjustments_keep_a_measured_frame) {
      ScratchLayouts root;
      const auto site = root.directory / "Lot" / "site";
      fs::create_directories (site);
      const auto path = site / "plot.txt";
      std::ofstream (path)
        << "MOPPE_PLOT 1\n# Keep this note.\nid lot\nname Initial\n"
           "location 55.900 24.7 riga\nnorth 11.00\nslope 1.75 -2.250\n"
           "corner 220 -60\ncorner 240 -60\ncorner 240 -35\ncorner 220 -35\n"
           "gate 232 -35\nopening 3.2\nfence 1.44\nstart 230 -41\n"
           "tree 225 -51 7 3 3 0.1 apple\nmark 220 -42 West fence\n"
           "landmark 205 -31 Orchard\nlandmark 236 -65 South lane\n";
      auto loaded = LocalProject::read (site);
      auto form = loaded.form ();
      MOPPE_CHECK (form.width == "20" && form.depth == "25");
      MOPPE_CHECK (form.slope_z == "-2.250" && form.north == "11.00");
      loaded.revise (form);
      MOPPE_CHECK (LocalProject::read (site).plot == loaded.plot);
      form.name = "Revised";
      form.latitude = "-33.2";
      form.longitude = "149.7";
      form.clock = "10";
      form.north = "-17,5";
      form.slope_x = "2";
      auto preview = loaded.preview (form);
      MOPPE_CHECK (preview.name == form.name && preview.managed ());
      MOPPE_CHECK (preview.spawn () == loaded.site.spawn ());
      MOPPE_CHECK (preview.convergence == -17.5f * u::deg);
      MOPPE_CHECK (preview.parcel.fence ().height == 1.44f * u::m);
      MOPPE_CHECK (LocalProject::read (site).plot == loaded.plot);
      auto changed = loaded.revise (form);
      MOPPE_CHECK (changed.plot_id == loaded.site.plot_id);
      auto reloaded = LocalProject::read (site);
      MOPPE_CHECK (reloaded.plot.contains ("# Keep this note."));
      MOPPE_CHECK (reloaded.plot.contains ("start 230 -41"));
      MOPPE_CHECK (reloaded.site.marks.size () == 1);
      MOPPE_CHECK (reloaded.site.marks[0].name == "West fence");
      MOPPE_CHECK (reloaded.site.landmarks.size () == 2);
      MOPPE_CHECK (reloaded.site.landmarks[0].name == "Orchard");
      MOPPE_CHECK (reloaded.site.clock.fixed_offset == 10.f * si::hour);
      auto expand = reloaded.form ();
      expand.width = "35.5";
      expand.fenced = false;
      auto wider = reloaded.revise (expand);
      MOPPE_CHECK (wider.parcel.bounds ().lo == plan_position (220, -60));
      MOPPE_CHECK (wider.parcel.bounds ().hi == plan_position (255.5f, -35));
      MOPPE_CHECK (wider.parcel.boundary ().empty ());
      MOPPE_CHECK (plan (wider.trees[0].foot) == plan_position (225, -51));
      MOPPE_CHECK (wider.parcel.contains (wider.spawn ()));
    }

    MOPPE_TEST (local_plot_adjustments_validate_new_layouts_and_disk_changes) {
      ScratchLayouts root;
      auto site = PlotForm {}.create (root.directory);
      auto source = LocalProject::read (site.directory);
      auto edit = source.form ();
      edit.width = "16";
      MOPPE_CHECK (source.preview (edit).parcel.bounds ().width () ==
                   16.f * u::m);
      Layouts files (site.directory.parent_path () / "design.garden");
      auto box = Proposal::make (Kind::bed, plan_position (20, 12));
      box.label = "Chard";
      files.create (site, { { box } }, "Spring");
      auto refused = [&] (std::string_view reason) {
        try {
          source.revise (edit);
          return false;
        } catch (const std::runtime_error& e) {
          return std::string_view (e.what ()).contains (reason);
        }
      };
      MOPPE_CHECK (refused ("Chard in Spring"));
      MOPPE_CHECK (LocalProject::read (site.directory).plot == source.plot);
      edit.width = "32";
      std::ofstream (site.directory / "plot.txt", std::ios::app)
        << "# Edited elsewhere.\n";
      MOPPE_CHECK (refused ("changed"));
      source = LocalProject::read (site.directory);
      MOPPE_CHECK (source.plot.ends_with ("# Edited elsewhere.\n"));
      const auto bigger = source.revise (edit);
      MOPPE_CHECK (files.start (bigger).items[0] == box);
    }

    MOPPE_TEST (shared_layout_opens_as_a_copy_only_on_its_own_plot) {
      ScratchLayouts root;
      const auto site = PlotForm {}.create (root.directory);
      Layouts layouts (site.directory.parent_path () / "design.garden", true);
      LayoutFile transfer {
        root.directory / "Garden.garden", "Herbs", true, {}
      };
      auto bed = Proposal::make (Kind::bed, plan_position (8, 6));
      bed.label = "Mynta";
      const Plan planting { { bed } };
      planting.save (site, transfer.file);
      layouts.create (site, {}, transfer.title);
      const auto previous = layouts.active ();
      MOPPE_CHECK (layouts.open (site, transfer) == planting);
      MOPPE_CHECK (layouts.title () == "Herbs 2");
      MOPPE_CHECK (layouts.previous () == previous);
      MOPPE_CHECK (Plan::read (site, previous).items.empty ());
      MOPPE_CHECK (Plan::read (site, transfer.file) == planting);

      auto another = site;
      another.plot_id += "-other";
      planting.save (another, transfer.file);
      bool rejected = false;
      try {
        layouts.open (site, transfer);
      } catch (const std::runtime_error&) {
        rejected = true;
      }
      MOPPE_CHECK (rejected);
      MOPPE_CHECK (layouts.title () == "Herbs 2");
      MOPPE_CHECK (layouts.previous () == previous);
      MOPPE_CHECK (layouts.list (site).size () == 3);
    }

    MOPPE_TEST (local_plot_duplicate_refuses_to_replace_other_files) {
      ScratchLayouts root;
      auto project = LocalProject::read (sample_site ());
      fs::create_directories (root.directory / "Taken");
      for (const auto* name : { "Taken", ".", "../Elsewhere" }) {
        bool rejected = false;
        try {
          project.duplicate (root.directory, name);
        } catch (const std::exception&) {
          rejected = true;
        }
        MOPPE_CHECK (rejected);
      }
      MOPPE_CHECK (fs::is_empty (root.directory / "Taken"));
      MOPPE_CHECK (projects (root.directory).empty ());
    }
  }
}
