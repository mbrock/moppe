#include "outline_editor.hh"

#include "edit.hh"
#include "number.hh"

#include <algorithm>
#include <format>

namespace moppe::garden {
  namespace {
    using u::m;
    using C = OutlineCommand;
  }

  OutlineEditor::OutlineEditor (PlotOutline p, Perimeter f)
      : drawing (std::move (p)), fence (f) {
    validate ();
  }

  bool OutlineEditor::validate () {
    try {
      preview = drawing.property (fence);
      error.clear ();
      return true;
    } catch (const std::exception& e) {
      preview.reset ();
      error = e.what ();
      return false;
    }
  }

  void OutlineEditor::replace (PlotOutline next) {
    auto before = std::exchange (drawing, std::move (next));
    if (!validate ()) {
      auto message = error;
      drawing = std::move (before);
      validate ();
      error = std::move (message);
    } else if (before != drawing) {
      history.remember (before);
    }
    selected = std::min (selected, drawing.corners.size () - 1);
  }

  std::optional<OutlineEditor::Pick>
  OutlineEditor::pick (plan_position_t at, meters_t radius) const {
    std::optional<Pick> result;
    auto near = [&] (Pick hit, plan_position_t p) {
      if (auto d = length (p - at); d < radius) {
        result = hit;
        radius = d;
      }
    };
    near ({ Pick::gate, drawing.entrance }, drawing.gate (fence.opening));
    for (size_t i = 0; i < drawing.corners.size (); ++i)
      near ({ Pick::corner, i }, drawing.corners[i]);
    if (result)
      return result;
    for (size_t i = 0; i < drawing.corners.size (); ++i)
      near ({ Pick::side, i }, drawing.edge (i).closest (at));
    return result;
  }

  void OutlineEditor::press (plan_position_t at, meters_t radius) {
    if (dragging () || !accept_input ())
      return;
    const auto hit = pick (at, radius);
    if (!hit)
      return;
    m_drag.emplace (drawing, at, at, radius * .2f);
    if (hit->part == Pick::gate || (m_gate && hit->part == Pick::side)) {
      m_gate = true;
      if (hit->part == Pick::side)
        drawing.move_gate (at, fence.opening);
      m_drag->anchor = drawing.gate (fence.opening);
    } else {
      m_gate = false;
      selected = hit->index;
      if (hit->part == Pick::side) {
        auto p = drawing.edge (selected).closest (at);
        drawing.insert (selected++, p, fence.opening);
      }
      m_drag->anchor = drawing.corners[selected];
    }
    validate ();
  }

  void OutlineEditor::move (plan_position_t at) {
    if (!m_drag)
      return;
    const auto delta = at - m_drag->press;
    auto p = m_drag->anchor;
    if (length (delta) > m_drag->threshold)
      p = snap ? snapped (p + delta) : p + delta;
    auto current =
      m_gate ? drawing.gate (fence.opening) : drawing.corners[selected];
    if (p == current)
      return;
    if (m_gate)
      drawing.move_gate (p, fence.opening);
    else
      drawing.corners[selected] =
        plan_position (std::clamp (x_of (p), meters_t {}, drawing.width),
                       std::clamp (z_of (p), meters_t {}, drawing.depth));
    validate ();
  }

  void OutlineEditor::release () {
    if (!m_drag)
      return;
    if (preview) {
      if (m_drag->before != drawing)
        history.remember (m_drag->before);
      m_drag.reset ();
    } else {
      auto message = error;
      cancel_edit ();
      error = std::move (message);
    }
  }

  bool OutlineEditor::cancel_edit () {
    if (!input && !m_drag)
      return false;
    input.reset ();
    if (m_drag) {
      drawing = std::move (m_drag->before);
      m_drag.reset ();
      selected = std::min (selected, drawing.corners.size () - 1);
    }
    validate ();
    return true;
  }

  std::string OutlineEditor::reading (Command field) const {
    auto p = drawing.corners[selected];
    auto offset =
      drawing.gate (fence.opening) - drawing.corners[drawing.entrance];
    auto amount = field == C::east    ? x_of (p)
                  : field == C::south ? z_of (p)
                                      : length (offset);
    return std::format ("{:.6g}", meters_value (amount));
  }

  bool OutlineEditor::accept_input () {
    if (!input)
      return true;
    if (input->replace) {
      input.reset ();
      return true;
    }
    auto v = decimal (input->text);
    if (!v || *v < 0.f) {
      error = "Enter a distance in metres.";
      return false;
    }
    auto n = *v * m;
    auto next = drawing;
    if (input->field == C::offset) {
      auto side = next.edge (next.entrance);
      auto span = length (side.b - side.a);
      auto end = PlotOutline::end_clearance (span, fence.opening);
      if (n < end || n > span - end) {
        error = std::format ("Choose a gate centre from {:.4g} to {:.4g} m.",
                             meters_value (end),
                             meters_value (span - end));
        return false;
      }
      next.fraction = scalar_value (n / span) * proportion[one];
    } else {
      auto& p = next.corners[selected];
      p = input->field == C::east ? plan_position (n, z_of (p))
                                  : plan_position (x_of (p), n);
      if (x_of (p) > next.width || z_of (p) > next.depth) {
        error = "Keep the corner inside the grid.";
        return false;
      }
    }
    replace (std::move (next));
    if (!error.empty ())
      return false;
    input.reset ();
    return true;
  }

  void OutlineEditor::preset (Command cmd) {
    auto w = drawing.width, d = drawing.depth;
    auto p = PlotOutline::rectangle (w, d);
    if (cmd != C::rectangle) {
      p.corners[1] = plan_position (w * .6f, {});
      p.corners.insert (p.corners.begin () + 2, plan_position (w, d * .4f));
      if (cmd == C::notch)
        p.corners.insert (p.corners.begin () + 2,
                          plan_position (w * .6f, d * .4f));
    }
    p.move_gate (drawing.gate (fence.opening), fence.opening);
    m_gate = false;
    selected = cmd == C::rectangle ? 0 : 2;
    replace (std::move (p));
  }

  void OutlineEditor::act (Command cmd) {
    if (m_drag || !accept_input ())
      return;
    auto n = drawing.corners.size ();
    switch (cmd) {
    case C::rectangle:
    case C::notch:
    case C::bevel:
      return preset (cmd);
    case C::undo:
    case C::redo:
      if (cmd == C::undo)
        history.undo (drawing);
      else
        history.redo (drawing);
      selected = std::min (selected, drawing.corners.size () - 1);
      validate ();
      break;
    case C::snap:
      snap = !snap;
      break;
    case C::gate:
    case C::corner:
      m_gate = cmd == C::gate;
      break;
    case C::previous:
    case C::next:
      selected = (selected + (cmd == C::previous ? n - 1 : 1)) % n;
      m_gate = false;
      break;
    case C::east:
    case C::south:
    case C::offset:
      input.emplace (cmd, reading (cmd));
      break;
    case C::split: {
      auto p = drawing;
      auto side = p.edge (selected);
      p.insert (selected, side.a + (side.b - side.a) / 2, fence.opening);
      replace (std::move (p));
      if (error.empty ())
        ++selected;
      break;
    }
    case C::remove:
      if (n > 3 && !m_gate) {
        auto p = drawing;
        p.remove (selected, fence.opening);
        replace (std::move (p));
      }
      break;
    case C::cancel:
    case C::done:
      break;
    }
  }
}
