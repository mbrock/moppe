#include "arrangement.hh"
#include "existing.hh"
#include "projects.hh"
#include "test_project.hh"

#include <tests/test.hh>

#include <limits>

namespace moppe::garden {
  namespace {
    using u::m;
    MOPPE_TEST (garden_row_preserves_edits_and_undoes_in_one_step) {
      auto site = PlotForm {}.preview ();
      Plan plan;
      History history;
      auto bed = Proposal::make (Kind::bed, {});
      bed.height = .47f * m;
      bed.angle = 90.f * u::deg;
      bed.crop = Crop::tomatoes;
      bed.mulch = { Covering::straw, .06f * m };
      bed.label = "Red tomatoes";
      Arrangement row (bed.kind);
      row.preview (site, plan, bed, plan_position (3.03f, 4.12f), true);
      MOPPE_CHECK (row.pin () && !row.ready ());
      row.preview (site, plan, bed, plan_position (12, 4), true);
      MOPPE_CHECK (row.interval () == 3.f * m);
      MOPPE_CHECK (row.pin ());
      MOPPE_CHECK (row.ready () && row.conflict ().empty ());
      row.count = 5;
      row.spacing = 2.25f * m;
      row.preview (site, plan, bed);
      MOPPE_CHECK (row.length () == 9.f * m);
      MOPPE_CHECK (row.pieces ().size () == 5);
      MOPPE_CHECK (plan.items.empty ());
      MOPPE_CHECK (row.apply (site, plan, bed, history));
      for (int i = 0; i < 5; ++i) {
        auto expected = bed;
        expected.at = plan_position (3.f + 2.25f * i, 4.f);
        MOPPE_CHECK (plan.items.at (i) == expected);
      }
      MOPPE_CHECK (!row.ready () && history.undo (plan));
      MOPPE_CHECK (plan.items.empty () && !history.can_undo ());
      MOPPE_CHECK (history.redo (plan) && plan.items.size () == 5);
    }

    MOPPE_TEST (garden_row_never_commits_a_partial_layout) {
      auto site = PlotForm {}.preview ();
      auto item = Proposal::make (Kind::bed, {});
      Plan plan;
      History history;
      Arrangement row (item.kind);
      auto invalid = std::numeric_limits<float>::quiet_NaN ();
      row.preview (site, plan, item, plan_position (invalid, 10), true);
      MOPPE_CHECK (!row.pin ());
      row.preview (site, plan, item, plan_position (3, 10));
      MOPPE_CHECK (row.pin ());
      row.preview (site, plan, item, plan_position (6, 10));
      MOPPE_CHECK (row.pin ());
      MOPPE_CHECK (!row.apply (site, plan, item, history));
      MOPPE_CHECK (row.pieces ()[0].blocked && !row.conflict ().empty ());
      row.spacing = invalid * m;
      MOPPE_CHECK (!row.apply (site, plan, item, history));
      row.spacing = 3.f * m;
      row.preview (site, plan, item);
      MOPPE_CHECK (row.conflict ().empty ());
      // Recheck the whole gesture against the current plan at commit.
      plan.items.push_back (
        Proposal::make (Kind::compost, plan_position (9, 10)));
      MOPPE_CHECK (!row.apply (site, plan, item, history));
      MOPPE_CHECK (row.pieces ()[2].blocked);
      MOPPE_CHECK (!row.pieces ()[1].blocked);
      row.spacing = 10.f * m;
      MOPPE_CHECK (!row.apply (site, plan, item, history));
      MOPPE_CHECK (plan.items.size () == 1 && !history.can_undo ());
      row.back ();
      row.spacing.reset ();
      row.preview (site, plan, item, plan_position (3, 22));
      MOPPE_CHECK (row.pin () && row.apply (site, plan, item, history));
      MOPPE_CHECK (history.undo (plan) && plan.items.size () == 1);
    }

    MOPPE_TEST (garden_connected_runs_close_at_corners_and_reject_crossings) {
      for (auto k : { Kind::fence, Kind::hedge, Kind::path }) {
        auto s = PlotForm {}.preview ();
        Proposal tool = Proposal::make (k, {});
        Plan plan;
        History history;
        Arrangement line (k);
        auto click = [&] (plan_position_t at) {
          line.preview (s, plan, tool, at, false, .4f * m);
          return line.pin ();
        };
        MOPPE_CHECK (click (plan_position (3, 5)) &&
                     click (plan_position (17, 5)) &&
                     click (plan_position (17, 17)));
        if (k != Kind::path) {
          MOPPE_CHECK (!click (plan_position (17, 7))); // doubles back
          MOPPE_CHECK (!click (plan_position (8, 2))); // cuts across first side
          MOPPE_CHECK (!line.conflict ().empty ());
          MOPPE_CHECK (line.points ().size () == 3);
        }
        MOPPE_CHECK (click (plan_position (3, 17)) &&
                     click (plan_position (3.2f, 4.9f)));
        MOPPE_CHECK (line.closed () && line.length () == 52.f * m);
        line.back ();
        MOPPE_CHECK (!line.closed () && click (plan_position (3, 5)));
        MOPPE_CHECK (line.apply (s, plan, tool, history));
        MOPPE_CHECK (plan.items.size () == 4);
        for (int i = 0; i < 4; ++i)
          MOPPE_CHECK (plan.accepts (s, plan.items[i], i));
        if (k == Kind::fence) {
          install_existing (s, plan);
          MOPPE_CHECK (s.hardscape.size () == 4);
        }
      }
    }

    MOPPE_TEST (garden_extend_an_existing_fence_across_a_large_plot) {
      ScratchLayouts root;
      PlotForm form;
      form.width = "160";
      auto site = form.create (root.directory);
      auto fence = Proposal::make (Kind::fence, {});
      auto start = plan_position (5.125f, 10.1f);
      auto fixed = fence.stretched (plan_position (5.125f, 2), start, false);
      install_existing (site, { { fixed } });
      Plan plan;
      History history;
      Arrangement run (Kind::fence);
      run.preview (site, plan, fence, plan_position (5.25f, 10), true, .4f * m);
      MOPPE_CHECK (run.cursor () == start && run.pin ());
      auto end = plan_position (129, 10.1f);
      run.preview (site, plan, fence, end);
      MOPPE_CHECK (run.pin () && run.apply (site, plan, fence, history));
      MOPPE_CHECK (plan.items.size () == 3);
      auto file = root.directory / "run.garden";
      plan.save (site, file);
      auto restored = Plan::read (site, file);
      auto p = start;
      for (const auto& segment : restored.items) {
        MOPPE_CHECK (segment.width <= 50.f * m);
        MOPPE_CHECK (length (segment.point (-.5f, 0) - p) < .001f * m);
        p = segment.point (.5f, 0);
      }
      MOPPE_CHECK (length (end - p) < .001f * m);
    }
  }
}
