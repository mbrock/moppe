#include "projects.hh"
#include "selection.hh"
#include "test_project.hh"

#include <tests/test.hh>

#include <limits>

namespace moppe::garden {
  namespace {
    using u::deg;
    using u::m;

    MOPPE_TEST (garden_selection_moves_en_bloc_and_keeps_unselected_order) {
      auto site = PlotForm {}.preview ();
      auto bed = Proposal::make (Kind::bed, plan_position (5, 6));
      bed.label = "Mārtiņš";
      bed.crop = Crop::carrots;
      bed.mulch = { Covering::leaves, .05f * m };
      const auto shed = Proposal::make (Kind::shed, plan_position (15, 6));
      auto other = bed.placed (plan_position (9, 6), false);
      other.label = "Second";
      const Plan before { { bed, shed, other } };
      auto plan = before;
      History history;
      Selection chosen;
      for (int i : { 2, 1, 0, 1 })
        chosen.toggle (plan, i);
      MOPPE_CHECK (chosen.indices () == (std::vector<int> { 0, 2 }));
      MOPPE_CHECK (chosen.bounds (plan).centre () == plan_position (7, 6));
      chosen.begin (site, plan, false);
      // The first item moves to where the last one used to stand.
      // Only a collision with the shed is a real obstruction.
      chosen.preview (site, plan, plan_position (11, 6));
      MOPPE_CHECK (!chosen.motion ()->problem.empty ());
      MOPPE_CHECK (!chosen.motion ()->pieces[0].blocked);
      MOPPE_CHECK (chosen.motion ()->pieces[1].blocked);
      MOPPE_CHECK (!chosen.apply (site, plan, history));
      MOPPE_CHECK (plan == before && !history.can_undo ());
      chosen.preview (
        site, plan, plan_position (11.09f, 6.01f), 90.f * deg, true);
      MOPPE_CHECK (chosen.motion ()->problem.empty ());
      MOPPE_CHECK (chosen.apply (site, plan, history));
      MOPPE_CHECK (plan.items[1] == shed);
      bed.at = plan_position (11, 4);
      other.at = plan_position (11, 8);
      bed.angle = other.angle = 90.f * deg;
      MOPPE_CHECK (plan.items[0] == bed && plan.items[2] == other);
      MOPPE_CHECK (history.undo (plan) && plan == before);
      MOPPE_CHECK (!history.can_undo () && history.redo (plan));
      MOPPE_CHECK (chosen.erase (plan, history));
      MOPPE_CHECK (plan.items == std::vector<Proposal> { shed });
      MOPPE_CHECK (history.undo (plan) && plan.items.size () == 3);
    }

    MOPPE_TEST (garden_selection_spaces_centres_without_reordering_the_plan) {
      auto site = PlotForm {}.preview ();
      Plan plan;
      for (auto p : { plan_position (16, 5),
                      plan_position (4, 8),
                      plan_position (8, 7) })
        plan.items.push_back (Proposal::make (Kind::bed, p));
      Selection group;
      History history;
      group.all (plan);
      group.line_up (site, plan, Selection::Line::row);
      MOPPE_CHECK (group.apply (site, plan, history));
      MOPPE_CHECK (plan.items[0].at == plan_position (16, 6.5f));
      MOPPE_CHECK (plan.items[1].at == plan_position (4, 6.5f));
      MOPPE_CHECK (plan.items[2].at == plan_position (10, 6.5f));
      group.line_up (site, plan, Selection::Line::column);
      MOPPE_CHECK (!group.apply (site, plan, history));
      MOPPE_CHECK (history.undo (plan) && !history.can_undo ());
      MOPPE_CHECK (plan.items[1].at == plan_position (4, 8));
    }

    MOPPE_TEST (garden_selection_copies_the_patio_and_its_furniture) {
      auto site = PlotForm {}.preview ();
      auto patio = Proposal::make (Kind::patio, plan_position (5, 5));
      auto bench = Proposal::make (Kind::bench, patio.at);
      bench.angle = 90.f * deg;
      auto post = Proposal::make (Kind::post, plan_position (9, 5));
      Plan plan { { patio, bench, post }, 14.f * m };
      History history;
      Selection chosen;
      chosen.all (plan);
      chosen.begin (site, plan, true);
      MOPPE_CHECK (!chosen.apply (site, plan, history));
      auto target = chosen.motion ()->pivot + plan_displacement ({}, 7 * m);
      chosen.preview (site, plan, target);
      for (int j = 0; j < 72; ++j)
        chosen.preview (site, plan, {}, 5.f * deg);
      MOPPE_CHECK (chosen.apply (site, plan, history));
      MOPPE_CHECK (plan.items.size () == 6);
      MOPPE_CHECK (plan.items[3].at == plan_position (5, 12));
      MOPPE_CHECK (plan.items[4].at == plan.items[3].at);
      MOPPE_CHECK (plan.items[4].angle == bench.angle);
      MOPPE_CHECK (plan.items[5].at == plan_position (9, 12));
      MOPPE_CHECK (plan.posts (site) == 2 && plan.hose == 14 * m);
      MOPPE_CHECK (chosen.indices () == (std::vector<int> { 3, 4, 5 }));
      ScratchLayouts files;
      auto file = files.directory / "Patios.garden";
      plan.save (site, file);
      MOPPE_CHECK (Plan::read (site, file) == plan);
      MOPPE_CHECK (history.undo (plan) && plan.items.size () == 3);
    }

    MOPPE_TEST (garden_selection_keeps_measured_beds_and_outlet_limit) {
      auto site = PlotForm {}.preview ();
      auto crop = Proposal::make (Kind::bed, plan_position (18, 8));
      crop.existing = true;
      crop.crop = Crop::berries;
      Plan plan { { crop } };
      for (int i = 0; i < 4; ++i)
        plan.items.push_back (
          Proposal::make (Kind::post, plan_position (4 + 3 * i, 4)));
      History history;
      Selection chosen;
      chosen.toggle (plan, 0);
      MOPPE_CHECK (chosen.indices ().empty ());
      chosen.all (plan);
      MOPPE_CHECK (chosen.indices ().size () == 4 && !chosen.contains (0));
      chosen.begin (site, plan, true);
      chosen.preview (site, plan, plan_position (8.5f, 11));
      MOPPE_CHECK (!chosen.apply (site, plan, history));
      MOPPE_CHECK (!history.can_undo () && plan.posts (site) == 4);
      chosen.cancel ();
      chosen.begin (site, plan, false);
      chosen.preview (site, plan, plan_position (8.5f, 11));
      MOPPE_CHECK (chosen.apply (site, plan, history));
      chosen.begin (site, plan, false);
      chosen.preview (site, plan, plan_position (0, 1));
      MOPPE_CHECK (!chosen.apply (site, plan, history));
      chosen.preview (
        site,
        plan,
        plan_position (std::numeric_limits<float>::quiet_NaN (), 4));
      MOPPE_CHECK (!chosen.apply (site, plan, history));
      chosen.cancel ();
      MOPPE_CHECK (chosen.erase (plan, history));
      MOPPE_CHECK (plan.items == std::vector<Proposal> { crop });
    }
  }
}
