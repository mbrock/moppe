#include "projects.hh"
#include "reference.hh"
#include "test_project.hh"

#include <tests/test.hh>

#include <fstream>
#include <limits>

namespace moppe::garden {
  namespace {
    using u::m;

    Reference sheet (const Survey& site) {
      auto picture = std::make_shared<platform::Picture> ();
      picture->width = 4;
      picture->height = 2;
      for (int i = 0; i < 24; ++i)
        picture->rgb.push_back (i * 10);
      Reference result { picture };
      result.fit (site.parcel.bounds ());
      return result;
    }

    MOPPE_TEST (local_plot_registers_a_picture_to_two_measured_positions) {
      auto site = PlotForm {}.preview ();
      Tracing edit { sheet (site) };
      MOPPE_CHECK (edit.draft.area ().width == 24 * m);
      MOPPE_CHECK (edit.draft.area ().depth == 12 * m);
      auto first = edit.draft.centre;
      auto second = first + plan_displacement (8 * m, {});
      edit.align ();
      MOPPE_CHECK (edit.on_image ());
      MOPPE_CHECK (!edit.pin (plan_position (-1, 0)).empty ());
      MOPPE_CHECK (edit.pin (first).empty ());
      MOPPE_CHECK (!edit.pin (first).empty ());
      MOPPE_CHECK (edit.pin (second).empty ());
      MOPPE_CHECK (!edit.on_image () && edit.matching ());
      edit.back ();
      MOPPE_CHECK (edit.on_image () && edit.pin (second).empty ());
      MOPPE_CHECK (edit.pin (plan_position (4, 3)).empty ());
      MOPPE_CHECK (!edit.pin (plan_position (4, 3)).empty ());
      MOPPE_CHECK (edit.draft.centre == first);
      MOPPE_CHECK (edit.pin (plan_position (4, 15)).empty ());
      MOPPE_CHECK (!edit.matching ());
      auto& ref = edit.draft;
      MOPPE_CHECK (ref.centre == plan_position (4, 3));
      MOPPE_CHECK (ref.width == 36 * m && ref.area ().depth == 18 * m);
      MOPPE_CHECK (ref.area ().frame.world (12 * m, {}) ==
                   plan_position (4, 15));
    }

    MOPPE_TEST (local_plot_alignment_composes_and_can_be_restarted) {
      auto site = PlotForm {}.preview ();
      Tracing edit { sheet (site) };
      edit.draft.rotate (37.f * u::deg);
      auto from = edit.draft.area ();
      auto x = plan_position (3, 10), y = plan_position (15, 5);
      edit.align ();
      MOPPE_CHECK (edit.pin (from.frame.world (-6 * m, -3 * m)).empty ());
      MOPPE_CHECK (edit.pin (from.frame.world (6 * m, -3 * m)).empty ());
      MOPPE_CHECK (edit.pin (x).empty () && edit.pin (y).empty ());
      auto to = edit.draft.area ();
      MOPPE_CHECK (length (to.frame.world (-to.width / 4, -to.depth / 4) - x) <
                   .00001f * m);
      MOPPE_CHECK (length (to.frame.world (to.width / 4, -to.depth / 4) - y) <
                   .00001f * m);
      edit.align ();
      edit.back ();
      MOPPE_CHECK (!edit.matching () && edit.draft.area () == to);
    }

    MOPPE_TEST (local_plot_reference_round_trips_without_the_original_file) {
      ScratchLayouts files;
      auto site = PlotForm {}.create (files.directory);
      MOPPE_CHECK (!Reference::read (site));
      auto original = sheet (site);
      original.rotate (-22.f * u::deg);
      original.ink = .45f * opacity[one];
      original.save (site);
      auto saved = Reference::read (site);
      MOPPE_CHECK (saved && saved->area () == original.area ());
      MOPPE_CHECK (saved->picture->rgb == original.picture->rgb);
      MOPPE_CHECK (saved->ink == original.ink);
      auto copy =
        LocalProject::read (site.directory).duplicate (files.directory, "B");
      auto duplicate = Reference::read (copy);
      MOPPE_CHECK (duplicate && duplicate->area () == original.area ());
      saved->rotate (5.f * u::deg);
      saved->save (site);
      MOPPE_CHECK (Reference::read (copy)->area () == original.area ());
      MOPPE_CHECK (Reference::read (site)->area () != original.area ());

      auto broken = original;
      broken.width = std::numeric_limits<float>::quiet_NaN () * m;
      MOPPE_CHECK (!broken.valid ());
      broken = original;
      broken.centre = plan_position (1000000.f, 0.f);
      MOPPE_CHECK (!broken.valid ());
      std::ofstream (Reference::file (copy), std::ios::binary) << "MOPREF01";
      bool rejected = false;
      try {
        Reference::read (copy);
      } catch (const std::exception&) {
        rejected = true;
      }
      MOPPE_CHECK (rejected && Survey::load (copy.directory).local_plot ());
    }
  }
}
