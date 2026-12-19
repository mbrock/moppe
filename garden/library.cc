#include "library.hh"
#include "layouts.hh"

#include <moppe/utf8.hh>

#include <algorithm>

namespace moppe::garden {
  Library::Library (fs::path directory) : root (std::move (directory)) {
    browse ();
    if (list.empty () && error.empty ())
      act (Action::project_new);
  }

  void Library::browse (const fs::path& current) {
    platform::set_text_input (false);
    field = -1;
    selected = -1;
    m_opening = m_shift = false;
    error.clear ();
    preview.reset ();
    list.clear ();
    try {
      list = projects (root);
      if (!list.empty ()) {
        auto it = std::ranges::find (list, current, &Project::site);
        select (it == list.end () ? 0 : int (it - list.begin ()));
      }
    } catch (const std::exception& e) {
      error = e.what ();
    }
  }

  void Library::select (int row) {
    if (creating () || row < 0 || row >= int (list.size ()))
      return;
    selected = row;
    layout = {};
    preview.reset ();
    error.clear ();
    // Keep measured terrain and photo data off the menu's critical path.
    if (!list[row].measured) {
      try {
        preview = Survey::load (list[row].site);
        layout = Layouts (list[row].site.parent_path () / "design.garden", true)
                   .start (*preview);
      } catch (const std::exception& e) {
        error = e.what ();
      }
    }
  }

  void Library::focus (int index) {
    if (index < 0 || index >= int (fields.size ()))
      return;
    field = index;
    replace = true;
    platform::set_text_input (true);
  }

  void Library::update () {
    error.clear ();
    try {
      preview = draft.preview ();
    } catch (const std::exception& e) {
      preview.reset ();
      error = e.what ();
    }
  }

  void Library::act (Action action, int arg) {
    using A = Action;
    switch (action) {
    case A::project_new: {
      draft = {};
      layout = {};
      const auto base = draft.name;
      for (int i = 2;
           std::ranges::any_of (list,
                                [&] (const Project& item) {
                                  return item.folder () == draft.name;
                                });
           ++i)
        draft.name = base + " " + std::to_string (i);
      focus (0);
      update ();
      break;
    }
    case A::projects:
      browse ();
      break;
    case A::project_select:
      if (!creating () && selected == arg)
        m_opening = true;
      else
        select (arg);
      break;
    case A::project_page:
      if (!list.empty ())
        select (
          std::clamp (first () + arg * page_size, 0, int (list.size ()) - 1));
      break;
    case A::project_field:
      if (creating ())
        focus (arg);
      break;
    case A::project_gate:
      if (creating () && arg >= 0 && arg < 4) {
        draft.gate = NewPlot::Side (arg);
        update ();
      }
      break;
    case A::project_fence:
      if (creating ()) {
        draft.fenced = arg != 0;
        if (!enabled (field))
          focus (field - 1);
        update ();
      }
      break;
    case A::project_open:
      m_opening = true;
      break;
    default:
      break;
    }
  }

  void Library::key (platform::Key k, bool down) {
    using Key = platform::Key;
    if (k == Key::Shift)
      m_shift = down;
    if (!down)
      return;
    if (k == Key::Enter)
      return act (Action::project_open);
    if (!creating ()) {
      if (k == Key::Up || k == Key::Down)
        select (selected + (k == Key::Up ? -1 : 1));
      if (k == Key::Left || k == Key::Right)
        act (Action::project_page, k == Key::Left ? -1 : 1);
      if (k == Key::F5)
        browse ();
      if (k == Key::N)
        act (Action::project_new);
      return;
    }
    if (k == Key::Escape)
      return browse ();
    if (k == Key::Tab) {
      const auto count = int (fields.size ());
      const auto step = m_shift ? count - 1 : 1;
      auto next = (field + step) % count;
      if (!enabled (next))
        next = (next + step) % count;
      focus (next);
    }
    if (k == Key::Backspace) {
      auto& value = draft.*fields[field].value;
      if (replace)
        value.clear ();
      else
        utf8::pop (value);
      replace = false;
      update ();
    }
  }

  void Library::text (std::string_view input) {
    if (!creating ())
      return;
    auto& value = draft.*fields[field].value;
    if (replace)
      value.clear ();
    utf8::append_line (value, input, field == 0 ? 48 : 16);
    replace = false;
    update ();
  }

  std::optional<Survey> Library::open () {
    if (!m_opening)
      return {};
    m_opening = false;
    if (creating ())
      return draft.create (root);
    if (selected >= 0)
      return Survey::load (list[selected].site);
    return {};
  }
}
