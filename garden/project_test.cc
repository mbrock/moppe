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
      MOPPE_CHECK (stored.features.items == original.features.items);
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
