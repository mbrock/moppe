#include "library.hh"
#include "edit.hh"
#include "layouts.hh"
#include "names.hh"
#include "welcome.hh"

#include <algorithm>

namespace moppe::garden {
  Library::Library (fs::path directory) : root (std::move (directory)) {
    browse ();
    if (list.empty () && error.empty ())
      act (Action::project_new);
  }

  void Library::browse (const fs::path& current) {
    platform::set_text_input (false);
    editor.reset ();
    source.reset ();
    revisions.clear ();
    revising = false;
    field = -1;
    selected = -1;
    m_opening = m_shift = false;
    error.clear ();
    preview.reset ();
    relief.clear ();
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

  void Library::show (Survey site) {
    relief.clear ();
    if (!site.planar ())
      relief = contours (site);
    preview = std::move (site);
  }

  void Library::select (int row) {
    if (in_form () || row < 0 || row >= int (list.size ()))
      return;
    selected = row;
    layout = {};
    preview.reset ();
    error.clear ();
    // Managed plots have a lightweight preview. Do not load the
    // photo textures, city meshes or a detached study while browsing.
    if (!list[row].detached) {
      try {
        show (Survey::load (list[row].site));
        layout = Layouts (list[row].site.parent_path () / "design.garden", true)
                   .start (*preview);
      } catch (const std::exception& e) {
        error = e.what ();
      }
    }
  }

  void Library::suggest_name (std::string base) {
    if (!valid_title (base))
      base = "My garden";
    draft.name = base;
    for (int i = 2; std::ranges::any_of (
           list,
           [&] (const Project& item) { return item.folder () == draft.name; });
         ++i) {
      auto suffix = " " + std::to_string (i);
      utf8::truncate (base, 48 - suffix.size ());
      draft.name = base + suffix;
    }
  }

  void Library::choose_design (int step) {
    if (!copying ())
      return;
    const auto count = int (source->designs.size ());
    design = (design + count + step) % count;
    layout = *source->designs[design].preview;
  }

  void Library::focus (int index) {
    if (index < 0 || index >= int (fields.size ()) || !enabled (index))
      return;
    field = index;
    replace = true;
    platform::set_text_input (true);
  }

  void Library::update () {
    error.clear ();
    if (copying ()) {
      if (!valid_title (draft.name))
        error = "Choose a short name without paths or dots at the ends.";
      return;
    }
    try {
      show (revising ? source->preview (draft) : draft.preview ());
    } catch (const std::exception& e) {
      preview.reset ();
      error = e.what ();
    }
  }

  void Library::act (Action action, int arg) {
    using A = Action;
    if (editor) {
      if (action == A::outline_command)
        command (OutlineCommand (arg));
      return;
    }
    switch (action) {
    case A::project_shape:
      if (in_form ()) {
        try {
          editor.emplace (draft.outline (), draft.perimeter ());
          platform::set_text_input (false);
        } catch (const std::exception& e) {
          error = e.what ();
        }
      }
      break;
    case A::project_new:
      source.reset ();
      revising = false;
      draft = {};
      layout = {};
      suggest_name (draft.name);
      focus (0);
      update ();
      break;
    case A::project_copy:
    case A::project_edit:
    case A::project_sample:
      try {
        if (action != A::project_sample && (selected < 0 || in_form ()))
          return;
        if (action == A::project_edit && list[selected].detached)
          return;
        auto path =
          action == A::project_sample ? sample_site () : list[selected].site;
        source = LocalProject::read (path);
        revising = action == A::project_edit;
        if (revising) {
          revisions = source->revisions ();
          draft = source->form ();
        } else {
          show (source->site);
          design = 0;
          choose_design (0);
          suggest_name (preview->name);
        }
        focus (0);
        update ();
      } catch (const std::exception& e) {
        error = e.what ();
      }
      break;
    case A::project_design:
      choose_design (arg);
      break;
    case A::project_survey:
      if (can_switch ()) {
        auto it = std::ranges::find (revisions, draft.revision);
        if (it == revisions.end () || ++it == revisions.end ())
          it = revisions.begin ();
        draft.revision = *it;
        if (!enabled (field))
          focus (7);
        update ();
      }
      break;
    case A::projects:
      browse ();
      break;
    case A::project_select:
      if (!in_form () && selected == arg)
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
      if (in_form ())
        focus (arg);
      break;
    case A::project_gate:
      if (in_form () && arg >= 0 && arg < 4) {
        draft.gate = PlotForm::Side (arg);
        update ();
      }
      break;
    case A::project_fence:
      if (in_form ()) {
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
    if (editor)
      return draw_key (k);
    if (k == Key::Enter)
      return act (Action::project_open);
    if (!in_form ()) {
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
    if (copying () && (k == Key::Left || k == Key::Right || k == Key::Tab))
      return choose_design (k == Key::Left || m_shift ? -1 : 1);
    if (k == Key::Tab) {
      const auto count = int (fields.size ());
      const auto step = m_shift ? count - 1 : 1;
      auto next = (field + step) % count;
      while (!enabled (next))
        next = (next + step) % count;
      focus (next);
    }
    if (k == Key::Backspace) {
      auto& value = draft.*fields[field].value;
      erase_from (value, replace);
      update ();
    }
  }

  void Library::text (std::string_view input) {
    if (!in_form ())
      return;
    if (editor) {
      if (auto& f = editor->input)
        type_into (f->text, f->replace, input, 12);
      return;
    }
    auto& value = draft.*fields[field].value;
    type_into (value, replace, input, field == 0 ? 48 : 16);
    update ();
  }

  void Library::command (OutlineCommand cmd) {
    using C = OutlineCommand;
    if (cmd == C::cancel || cmd == C::done) {
      if (cmd == C::done) {
        if (editor->dragging () || !editor->accept_input () || !editor->preview)
          return;
        draft.shape = std::move (editor->drawing);
      }
      editor.reset ();
      focus (field);
      update ();
    } else {
      editor->act (cmd);
      platform::set_text_input (editor->input.has_value ());
    }
  }

  void Library::draw_key (platform::Key k) {
    using Key = platform::Key;
    using C = OutlineCommand;
    if (k == Key::Escape) {
      if (editor->cancel_edit ())
        platform::set_text_input (false);
      else
        command (C::cancel);
      return;
    }
    if (auto& f = editor->input) {
      if (k == Key::Backspace)
        erase_from (f->text, f->replace);
      if (k == Key::Enter && editor->accept_input ())
        platform::set_text_input (false);
      if (k == Key::Tab)
        command (f->field == C::east    ? C::south
                 : f->field == C::south ? C::east
                                        : C::offset);
      return;
    }
    switch (k) {
    case Key::Enter:
      return command (C::done);
    case Key::Z:
      return command (m_shift ? C::redo : C::undo);
    case Key::Y:
      return command (C::redo);
    case Key::Backspace:
      return command (C::remove);
    case Key::Left:
      return command (C::previous);
    case Key::Right:
      return command (C::next);
    case Key::Tab:
      return command (editor->gate_selected () ? C::offset : C::east);
    default:
      break;
    }
  }

  void Library::pointer (Pointer kind, int w, int h, points_t x, points_t y) {
    if (!editor || (kind != Pointer::press && !editor->dragging ()))
      return;
    panel::DrawingBoard board ({ w, h }, editor->drawing);
    auto at = board.plot (x, y);
    if (kind == Pointer::press) {
      editor->press (at, board.radius ());
      platform::set_text_input (editor->input.has_value ());
    } else {
      editor->move (at);
      if (kind == Pointer::release)
        editor->release ();
    }
  }

  std::optional<Survey> Library::open () {
    if (!m_opening)
      return {};
    m_opening = false;
    if (revising)
      return source->revise (draft);
    if (copying ())
      return source->duplicate (root, draft.name, design);
    if (in_form ())
      return draft.create (root);
    if (selected >= 0)
      return Survey::load (list[selected].site);
    return {};
  }
}
