#include "garden.hh"

#include <algorithm>

namespace moppe::garden {
  void Garden::select_action (Action action, int arg) {
    using A = Action;
    if (action == A::select) {
      if (m_inspect.selection)
        return cancel ();
      if (m_view.mode != Mode::plan || m_view.routes () || m_view.water)
        return;
      auto active = m_inspect.selected;
      cancel ();
      show_plan (true);
      auto& group = m_inspect.selection.emplace ();
      if (active)
        group.toggle (m_plan, *active);
      return;
    }
    if (!m_inspect.selection)
      return;
    auto& group = *m_inspect.selection;
    const auto& ids = group.indices ();
    m_inspect.conflict = {};
    switch (action) {
    case A::select_all:
      group.all (m_plan);
      return;
    case A::select_none:
      group.clear ();
      return;
    case A::select_one:
      if (ids.size () == 1) {
        auto i = ids.front ();
        cancel ();
        m_inspect.selected = i;
        m_inspect.at = m_plan.items[i].at;
        m_inspect.pinned = true;
      }
      return;
    case A::move_selection:
    case A::copy:
      m_inspect.until = {};
      group.begin (m_site, m_plan, action == A::copy);
      return;
    case A::stop_moving:
      group.cancel ();
      m_down = false;
      m_anchor.reset ();
      return;
    case A::align_selection:
      if (ids.size () >= 2) {
        group.line_up (m_site, m_plan, Selection::Line (arg));
        finish_selection (true);
      }
      return;
    case A::turn_selection: {
      if (ids.empty ())
        return;
      const bool moving = group.motion ().has_value ();
      if (!moving)
        group.begin (m_site, m_plan, false);
      group.preview (m_site, m_plan, {}, arg * u::deg);
      if (moving)
        m_inspect.conflict = group.motion ()->problem;
      else
        finish_selection (true);
      return;
    }
    case A::remove:
      if (group.erase (m_plan, m_layouts.history ())) {
        m_view.rain.source = -1;
        cancel ();
        save ();
      }
      return;
    default:
      return;
    }
  }

  void Garden::finish_selection (bool drop) {
    auto& group = *m_inspect.selection;
    if (group.apply (m_site, m_plan, m_layouts.history ()))
      save ();
    else if (group.motion ()) {
      say (std::string (group.motion ()->problem));
      if (drop)
        group.cancel ();
    }
    m_inspect.conflict = {};
  }

  // The down point is a ground anchor only when dragging a selected
  // object. Starting anywhere else drags a screen-space selection box.
  void Garden::select_down () {
    auto& group = *m_inspect.selection;
    if (group.motion () || m_held.contains (Key::Shift))
      return;
    if (auto q = pick ())
      if (auto hit = m_plan.find (*q); hit && group.contains (*hit))
        m_anchor = pointer_ground ();
  }

  void Garden::select_move () {
    auto& group = *m_inspect.selection;
    if (!group.motion ()) {
      if (!m_dragged || !m_down)
        return;
      m_inspect.until = {};
      if (!m_anchor) {
        m_inspect.marquee = render::ScreenBounds { std::min (m_x0, m_x),
                                                   std::min (m_y0, m_y),
                                                   std::max (m_x0, m_x),
                                                   std::max (m_y0, m_y) };
        return;
      }
      group.begin (m_site, m_plan, false);
    }
    if (!group.motion ())
      return;
    auto at = pointer_ground ();
    if (!at || (m_view.hud && m_panel.button (m_x, m_y))) {
      m_inspect.conflict = m_anchor ? "Release on the ground to move" : "";
      return;
    }
    if (m_anchor)
      *at = group.motion ()->pivot + (*at - *m_anchor);
    group.preview (m_site, m_plan, at, {}, m_view.snap);
    m_inspect.conflict = group.motion ()->problem;
  }

  void Garden::select_up () {
    auto& group = *m_inspect.selection;
    if (group.motion ()) {
      if (pointer_ground () && (!m_view.hud || !m_panel.button (m_x, m_y))) {
        select_move ();
        finish_selection (m_anchor.has_value ());
      } else if (m_anchor)
        select_action (Action::stop_moving);
      return;
    }
    if (auto box = m_inspect.marquee) {
      if (!m_held.contains (Key::Shift))
        group.clear ();
      const auto frame = camera ();
      for (int i = 0; i < int (m_plan.items.size ()); ++i) {
        const auto& item = m_plan.items[i];
        if (item.existing || group.contains (i))
          continue;
        const auto p = frame.screen (m_site.on_ground (item.at, .12f * u::m));
        if (p && box->contains (p->x () * u::pt, p->z () * u::pt))
          group.toggle (m_plan, i);
      }
      m_inspect.marquee.reset ();
    } else if (auto q = pick ()) {
      if (auto i = m_plan.find (*q)) {
        if (m_plan.items[*i].existing)
          say ("Measured beds stay in place");
        else
          group.toggle (m_plan, *i);
      } else if (!m_held.contains (Key::Shift))
        group.clear ();
    }
  }
}
