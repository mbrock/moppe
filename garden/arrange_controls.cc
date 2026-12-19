#include "garden.hh"

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  void Garden::arrange_at (std::optional<plan_position_t> at) {
    auto& a = *m_inspect.arrangement;
    auto magnet =
      std::clamp (m_view.distance / camera ().focal * (11.f * u::pt),
                  .05f * u::m,
                  .8f * u::m);
    a.preview (m_site, m_plan, *m_inspect.placing, at, m_view.snap, magnet);
    m_inspect.conflict = a.conflict ();
    m_inspect.at = a.cursor ();
    if (m_inspect.at && !m_site.ground.back ().sample (*m_inspect.at))
      m_inspect.at.reset ();
  }

  void Garden::pin_arrangement () {
    auto& a = *m_inspect.arrangement;
    if (a.pin ())
      arrange_at ();
    else if (!a.conflict ().empty ())
      say (std::string (a.conflict ()));
  }

  void Garden::arrange_action (Action action, int arg) {
    using A = Action;
    auto& draft = m_inspect.arrangement;
    if (!m_inspect.placing || m_view.mode != Mode::plan)
      return;
    const auto& item = *m_inspect.placing;
    if (action == A::arrange) {
      if (!arg)
        draft.reset ();
      else if (!draft)
        draft.emplace (item.kind);
      hover ();
      return;
    }
    if (!draft)
      return;
    auto& a = *draft;
    if (action == A::arrange_back) {
      a.back ();
    } else if (action == A::arrange_count) {
      a.count = std::clamp (a.count + arg, 2, Arrangement::max_count);
    } else if (action == A::arrange_spacing) {
      if (arg) {
        auto step = (m_held.contains (Key::Shift) ? .05f : .25f) * u::m;
        auto initial = a.interval () > meters_t {}
                         ? a.interval ()
                         : std::max (item.width, item.depth) + .5f * u::m;
        auto current = std::round (scalar_value (initial / step));
        a.spacing =
          std::clamp ((current + arg) * step, .2f * u::m, 50.f * u::m);
      } else
        a.spacing.reset ();
    } else if (action == A::arrange_apply) {
      if (!a.ready ()) {
        say ("Pick a start and end on the plan");
        return;
      }
      const auto first = int (m_plan.items.size ());
      if (a.apply (m_site, m_plan, item, m_layouts.history ())) {
        m_inspect = {};
        if (int (m_plan.items.size ()) > first + 1)
          m_inspect.selection.emplace ().all (m_plan, first);
        else {
          m_inspect.selected = first;
          m_inspect.at = m_plan.items.back ().at;
          m_inspect.pinned = true;
        }
        save ();
        return;
      }
    }
    arrange_at ();
  }
}
