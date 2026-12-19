#include "garden.hh"

#include <algorithm>
#include <chrono>
#include <iostream>

namespace moppe::garden {
  // Most sessions need no photo. Defer even reading the RGB data
  // until asked, then share it with the site editor and other layouts.
  void Garden::load_reference () {
    if (m_view.reference)
      return;
    try {
      m_view.reference = Reference::read (m_site);
    } catch (const std::exception& e) {
      std::cerr << "Dārzs: " << e.what () << '\n';
      say ("Cannot read the reference. Choose an image to replace it.");
    }
  }

  void Garden::open_reference (const fs::path& path) {
    if (!m_site.local_plot ())
      throw std::invalid_argument ("Use a reference image with a local plot.");
    Reference ref { std::make_shared<platform::Picture> (
      platform::read_picture (path)) };
    ref.fit (m_site.parcel.bounds ());
    if (!ref.valid ())
      throw std::runtime_error ("Unable to fit this image to the plot.");
    m_inspect.tracing.emplace ().draft = std::move (ref);
    m_inspect.until = {};
    m_reset = true;
  }

  void Garden::picture_ready () {
    using namespace std::chrono_literals;
    if (!m_picture_picker.valid () ||
        m_picture_picker.wait_for (0s) != std::future_status::ready)
      return;
    try {
      auto path = m_picture_picker.get ();
      if (!path.empty () && m_inspect.tracing)
        open_reference (path);
    } catch (const std::exception& e) {
      say (e.what ());
    }
  }

  void Garden::trace_action (TraceAction action) {
    using T = TraceAction;
    if (action == T::edit) {
      if (!m_site.local_plot ())
        return;
      if (m_view.mode != Mode::plan)
        act (Action::plan);
      cancel ();
      m_view.hud = true;
      m_view.water = m_view.help = false;
      act (Action::terrain);
      load_reference ();
      if (m_view.editing_site) {
        if (m_view.reference)
          m_view.show_reference = !m_view.show_reference;
        else
          say ("Open an image in Plan after saving the site.");
        return;
      }
      auto& edit = m_inspect.tracing.emplace ();
      if (m_view.reference)
        edit.draft = *m_view.reference;
      return;
    }
    if (!m_inspect.tracing)
      return;
    m_inspect.until = {};
    auto& edit = *m_inspect.tracing;
    auto& ref = edit.draft;
    m_reset = true;
    if (action == T::cancel) {
      if (edit.removing)
        edit.removing = false;
      else if (edit.matching ())
        edit.next = -1;
      else
        cancel ();
      return;
    }
    if (edit.removing) {
      if (action == T::confirm) {
        std::error_code error;
        fs::remove (Reference::file (m_site), error);
        if (error)
          return say ("Could not remove this image. Check the site folder.");
        m_view.reference.reset ();
        m_view.show_reference = false;
        cancel ();
        say ("Removed this plot’s reference image.");
      }
      return;
    }
    if (action == T::remove && m_view.reference == ref) {
      edit.removing = true;
      return;
    }
    if (action == T::toggle && m_view.reference == ref) {
      m_view.show_reference = !m_view.show_reference;
      return cancel ();
    }
    if (action == T::choose) {
      if (!m_picture_picker.valid ())
        m_picture_picker = platform::choose_picture ();
      return;
    }
    if (!ref.picture)
      return;
    if (action == T::back)
      return edit.back ();
    if (edit.matching ())
      return;
    const auto turn = (m_held.contains (Key::Shift) ? 5.f : 90.f) * u::deg;
    switch (action) {
    case T::align:
      edit.align ();
      break;
    case T::fit:
      ref.fit (m_site.parcel.bounds ());
      break;
    case T::dim:
    case T::brighten:
      ref.ink =
        std::clamp (ref.ink + (action == T::dim ? -.1f : .1f) * opacity[one],
                    .05f * opacity[one],
                    1.f * opacity[one]);
      break;
    case T::turn_left:
    case T::turn_right:
      ref.rotate (action == T::turn_left ? -turn : turn);
      break;
    case T::smaller:
    case T::larger: {
      auto next = ref;
      const auto step = m_held.contains (Key::Shift) ? 1.01f : 1.1f;
      next.width *= action == T::larger ? step : 1.f / step;
      if (next.valid ())
        ref = next;
      break;
    }
    case T::keep:
      try {
        ref.save (m_site);
        m_view.reference = ref;
        m_view.show_reference = true;
        cancel ();
        say ("Image saved for this plot. P hides or shows it.");
      } catch (const std::exception& e) {
        std::cerr << "Dārzs: " << e.what () << '\n';
        say ("Could not save this image. Check the site folder.");
      }
      break;
    default:
      break;
    }
  }

  void Garden::trace_key (Key k) {
    using T = TraceAction;
    m_held.insert (k);
    switch (k) {
    case Key::Escape:
      return trace_action (T::cancel);
    case Key::Enter:
      return trace_action (T::keep);
    case Key::Backspace:
      return trace_action (T::back);
    case Key::R:
      return trace_action (T::turn_right);
    case Key::F5:
      return act (Action::save_picture);
    default:
      return;
    }
  }

  void Garden::trace_down () {
    auto& edit = *m_inspect.tracing;
    if (!edit.matching () && !edit.removing && edit.draft.picture) {
      m_anchor = pointer_ground ();
      edit.drag_from = edit.draft.centre;
    }
  }

  void Garden::trace_move () {
    if (m_anchor)
      if (auto q = pointer_ground ()) {
        auto& edit = *m_inspect.tracing;
        auto moved = edit.draft;
        moved.centre = edit.drag_from + (*q - *m_anchor);
        if (moved.valid ())
          edit.draft = std::move (moved);
      }
  }

  void Garden::trace_up () {
    auto& edit = *m_inspect.tracing;
    if (!edit.matching () || m_dragged)
      return;
    auto q = pointer_ground ();
    if (!q)
      return say ("Choose a point on the ground");
    if (!edit.on_image ()) {
      // In the target view a click near a measured corner gets its
      // exact coordinates. Compare in display points, also on a slope.
      const auto frame = camera ();
      auto best = 12.f * u::pt;
      for (auto corner : m_site.parcel.corners ())
        if (auto at = frame.screen (m_site.on_ground (corner))) {
          const auto d = std::hypot (at->x () - points_value (m_x),
                                     at->z () - points_value (m_y)) *
                         u::pt;
          if (d < best) {
            q = corner;
            best = d;
          }
        }
    }
    m_inspect.until = {};
    if (auto error = edit.pin (*q); !error.empty ())
      say (std::string (error));
    else if (!edit.matching ())
      say ("Aligned. Check the scale before saving.");
    m_reset = true;
  }
}
