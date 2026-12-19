#include "outline_editor.hh"
#include "projects.hh"

#include <tests/test.hh>

#include <algorithm>

namespace moppe::garden {
  namespace {
    using u::m;
    MOPPE_TEST (local_plot_drawn_corners_follow_the_measured_frame) {
      PlotForm draft;
      draft.width = "20";
      draft.depth = "30";
      auto p = draft.outline ();
      auto gap = draft.perimeter ().opening;
      p.insert (0, plan_position (8, 0), gap);
      p.insert (1, plan_position (8, 10), gap);
      p.corners[3] = plan_position (20, 10);
      MOPPE_CHECK (p.gate (gap) == plan_position (10, 30));
      draft.shape = p;
      auto s = draft.preview ();
      MOPPE_CHECK (s.parcel.area () == 480.f * u::m2);
      MOPPE_CHECK (!s.parcel.contains (plan_position (14, 6)));
      MOPPE_CHECK (s.spawn () == plan_position (10, 27));
      p.move_gate (plan_position (15, 9.5f), gap);
      draft.shape = p;
      draft.width = "30";
      draft.depth = "15";
      s = draft.preview ();
      MOPPE_CHECK (s.parcel.area () == 360.f * u::m2);
      MOPPE_CHECK (s.parcel.gate () == plan_position (22.5f, 5));
      MOPPE_CHECK (s.spawn () == plan_position (22.5f, 7.5f));
      MOPPE_CHECK (s.clear (s.spawn (), .4f * m));
      std::ranges::reverse (p.corners);
      p.move_gate (plan_position (15, 9.5f), gap);
      draft.shape = p;
      MOPPE_CHECK (length (draft.preview ().spawn () - s.spawn ()) < .001f * m);
    }

    MOPPE_TEST (local_plot_gate_stays_on_its_side_after_edits) {
      PlotForm draft;
      auto p = draft.outline ();
      auto gap = draft.perimeter ().opening;
      p.move_gate (plan_position (.2f, 3.75f), gap);
      MOPPE_CHECK (p.gate (gap) == plan_position (0, 3.75f));
      p.insert (3, plan_position (0, 14), gap);
      MOPPE_CHECK (p.entrance == 4);
      MOPPE_CHECK (length (p.gate (gap) - plan_position (0, 3.75f)) <
                   .001f * m);
      p.remove (4, gap);
      MOPPE_CHECK (p.entrance == 3);
      p.move_gate (plan_position (0, .1f), gap);
      MOPPE_CHECK (p.gate (gap) == plan_position (0, 1.5f));
      p.corners[0] = plan_position (4, 0);
      draft.shape = p;
      auto s = draft.preview ();
      MOPPE_CHECK (s.parcel.contains (s.spawn ()));
      MOPPE_CHECK (s.clear (s.spawn (), .4f * m));
      MOPPE_CHECK (length (s.parcel.gate () - p.corners[0]) >= 1.499f * m);
      p.remove (0, gap);
      MOPPE_CHECK (p.entrance < 3);
      auto next = p.property (draft.perimeter ());
      MOPPE_CHECK (next.parcel.contains (next.start));
    }

    MOPPE_TEST (local_plot_split_and_measure_short_sides) {
      using C = OutlineCommand;
      PlotForm draft { .width = "4.01", .depth = "200" };
      OutlineEditor editor (draft.outline (), draft.perimeter ());
      editor.act (C::split);
      MOPPE_CHECK (editor.selected == 1 && editor.preview);
      MOPPE_CHECK (editor.drawing.corners[1] == plan_position (2.005f, 0));
      editor.act (C::south);
      editor.input->replace = false;
      editor.input->text = "0.12";
      MOPPE_CHECK (editor.accept_input ());
      draft.shape = editor.drawing;
      draft.width = "200";
      MOPPE_CHECK (draft.preview ().parcel.bounds ().width () == 200 * m);
    }

    MOPPE_TEST (local_plot_boundary_drag_and_undo_are_one_transaction) {
      using C = OutlineCommand;
      PlotForm draft;
      OutlineEditor editor (draft.outline (), draft.perimeter ());
      auto rectangle = editor.drawing;
      const auto radius = .6f * m;
      editor.press (plan_position (0, 15), radius);
      editor.move (plan_position (3.4f, 15));
      editor.move (plan_position (4.11f, 14.4f));
      editor.release ();
      MOPPE_CHECK (editor.selected == 4);
      MOPPE_CHECK (editor.drawing.corners[4] == plan_position (4, 14.5f));
      MOPPE_CHECK (editor.preview && editor.history.can_undo ());
      auto inserted = editor.drawing;
      editor.act (C::undo);
      MOPPE_CHECK (editor.drawing == rectangle);
      MOPPE_CHECK (!editor.history.can_undo () && editor.history.can_redo ());
      editor.act (C::redo);
      MOPPE_CHECK (editor.drawing == inserted);
      editor.press (plan_position (4, 14.5f), radius);
      editor.move (plan_position (24, 14));
      MOPPE_CHECK (!editor.preview && !editor.error.empty ());
      editor.release ();
      MOPPE_CHECK (editor.drawing == inserted && editor.preview);
      MOPPE_CHECK (!editor.error.empty ());
      editor.press (plan_position (4, 14.5f), radius);
      editor.move (plan_position (6, 17));
      MOPPE_CHECK (editor.cancel_edit ());
      MOPPE_CHECK (editor.drawing == inserted);
      editor.act (C::remove);
      MOPPE_CHECK (editor.drawing == rectangle);
      editor.act (C::undo);
      MOPPE_CHECK (editor.drawing == inserted);
      editor.act (C::undo);
      MOPPE_CHECK (editor.drawing == rectangle);
    }

    MOPPE_TEST (local_plot_editor_gate_move_and_exact_input) {
      using C = OutlineCommand;
      PlotForm draft;
      OutlineEditor editor (draft.outline (), draft.perimeter ());
      editor.act (C::notch);
      MOPPE_CHECK (editor.preview && editor.drawing.corners.size () == 6);
      editor.act (C::east);
      editor.input->text = "25";
      editor.input->replace = false;
      MOPPE_CHECK (!editor.accept_input () && editor.input);
      editor.input->text = "16,8";
      MOPPE_CHECK (editor.accept_input () && !editor.input);
      MOPPE_CHECK (x_of (editor.drawing.corners[2]) == 16.8f * m);
      auto before = editor.drawing;
      editor.press (plan_position (12, 32), 1.f * m);
      editor.move (plan_position (23, 20));
      editor.release ();
      MOPPE_CHECK (editor.gate_selected ());
      MOPPE_CHECK (editor.drawing.entrance == 3);
      MOPPE_CHECK (editor.preview &&
                   editor.preview->start == plan_position (21, 20));
      editor.act (C::undo);
      MOPPE_CHECK (editor.drawing == before);
      editor.act (C::offset);
      editor.input->text = "0.5";
      editor.input->replace = false;
      MOPPE_CHECK (!editor.accept_input ());
      editor.input->text = "3.5";
      MOPPE_CHECK (editor.accept_input ());
      MOPPE_CHECK (!editor.history.can_redo ());
      MOPPE_CHECK (editor.preview->parcel.gate () == plan_position (20.5f, 32));
      editor.act (C::bevel);
      MOPPE_CHECK (editor.preview && editor.drawing.corners.size () == 5);
    }
  }
}
